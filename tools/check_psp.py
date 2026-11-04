#!/usr/bin/env python3
"""The PSP build's gates (docs/design.md §14): what a built module imports and exports, that no newlib is linked in,
the stack frames gcc reports (-fstack-usage) and the worst stack chain from each thread entry (-fcallgraph-info=su).

  python3 tools/check_psp.py --module resident build/psp/release/rubi.elf --su build/psp/release/su \
      [--entry module_start=RUBI_STACK_MODULE_START --entry rubi_main=RUBI_STACK_RESIDENT]

An entry's limit is a number or a name from include/rubi_ledger_budget.h. --src DIR adds the entries the code
declares: module_start (its declared start-thread stack), module_stop (the firmware's 4 KiB default: no
module_stop_thread_parameter), and the entry and stack of every rubi_thread_create() call in DIR's C files. An entry
that is in no .ci file fails (it would count as 0 B). A chain that calls into the firmware (a function with no frame in
any .ci file) gets FIRMWARE_ALLOWANCE bytes added once [estimate until measured on a PSP: the firmware's frames run on
our stack there]. Recursion and indirect calls not listed in INDIRECT fail the check (their depth is unknown).

The hooks (design §14): every function whose name starts with HOOK_PREFIX runs on a game thread's kernel stack inside
a syscall; it and everything it calls must keep each frame within HOOK_FRAME_MAX bytes.
"""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_ledger import ROOT, parse_budget  # noqa: E402

# The libraries each module may import. Kernel modules use kernel exports only: a *ForUser library or a user library
# would be the game's API, and some of them take the game's memory.
ALLOWED = {
    "resident": {
        "IoFileMgrForKernel", "SysMemForKernel", "SysclibForKernel", "ThreadManForKernel", "ModuleMgrForKernel",
        "LoadCoreForKernel", "UtilsForKernel", "InterruptManagerForKernel", "KDebugForKernel", "StdioForKernel",
        "SystemCtrlForKernel", "sceCtrl_driver", "sceDisplay_driver", "scePower_driver", "sceReg_driver",
        "sceGe_driver", "sceSyscon_driver", "sceImpose_driver", "LoadExecForKernel", "sceSysEventForKernel",
    },
}
ALLOWED["ui"] = ALLOWED["resident"]
ALLOWED["probe"] = ALLOWED["resident"]  # the debug build's test module (probe/)
NEWLIB = {"malloc", "_malloc_r", "free", "_free_r", "printf", "_printf_r", "sprintf", "fopen", "_sbrk", "sbrk",
          "_sbrk_r", "__sinit", "_impure_ptr"}
FRAME_MAX = {"resident": 1024, "ui": 4096, "probe": 1024}
FIRMWARE_ALLOWANCE = 2048  # [estimate], design §14
MODULE_STOP_STACK = 4096   # the firmware's default for a kernel module's stop thread [cited: uOFW modulemgr.c:1260]
# rubi_thread_create(item, "name", entry, prio, stack) and rubi_thread_create_in(..., stack, pid)
THREAD_CREATE = re.compile(r"rubi_thread_create(?:_in)?\s*\(\s*[A-Z0-9_]+\s*,\s*\"[^\"]*\"\s*,\s*([A-Za-z_]\w*)\s*,\s*"
                           r"[^,]+,\s*([A-Za-z0-9_]+)\s*(?:,[^,)]+)?\)")
# The syslib exports the module manager reads (NIDs: the first 4 bytes of SHA-1 of the name, little-endian). A link
# with --gc-sections drops them.
SYSLIB_NIDS = {"module_start": 0xD632ACDB, "module_stop": 0xCEE8593C, "module_info": 0xF01D73A7,
               "module_start_thread_parameter": 0x0F7C276C}
# Per module: the resident module also marks the clean exit in LoadExec's reboot phase (design §12).
SYSLIB_EXTRA = {"resident": {"module_reboot_phase": 0xADF12745}, "ui": {}}
# Each module's declared start-thread stack (module_start_thread_parameter).
START_STACK = {"resident": "RUBI_STACK_MODULE_START", "ui": "RUBI_BUDGET_XB_UI_START_STACK"}
HOOK_PREFIX = "hook_"
HOOK_FRAME_MAX = 256  # design §14: a hook runs on the game thread's kernel stack

# Indirect calls, by caller: the functions each may call through a pointer. A function (caller or target) is named by
# its name without GCC's .isra/.part/.constprop suffixes; a static one may be named with its file too ("file.c:name"),
# which matches only that file's. A caller named so is matched first. A target named by its name alone counts as the
# deepest of the module's functions with that name. An indirect call not listed fails the chain check (its depth would be
# unknown), and so does a listed target the module has no function of (it would count as 0 B); add an indirect call's
# targets here when you add one. Two targets are not functions: "firmware" is a call into the firmware
# (FIRMWARE_ALLOWANCE), and "host" a call from rubi_ui.prx into rubi.prx's RubiHost callbacks (HOST_FRAMES, checked on
# rubi.prx with --host).
# One list serves every module that links the caller, so each of its targets must exist in each of them: a callback of
# Rubi's core (the readings' stop callback) is named alike in every module that sets one (stopper). INDIRECT_BY_MODULE
# adds a --module's own entries, and its list replaces INDIRECT's for the same caller; rubi_ui.prx, the UI libraries'
# module and the dictionary's module are all checked as ui.
INDIRECT = {
    "rubi_probe": ["query", "total_free", "max_free", "line"],
    "rubi_probe_is_ppsspp": ["query"],
    # the debug build's probe (core/partition.c, plugin/debug/dprobe.c), through plugin/probe.c's ops
    "rubi_probe_compact": ["query", "total_free", "max_free"],
    "rubi_partition_check": ["query"],
    "dprobe.c:query_parts": ["query"],
    "dprobe.c:free_line": ["total_free", "max_free"],
    # The dictionary (ui/dict.c, ui/readings.c): Rubi's core/local_dict.c calls VjoPlatform.file_open and the VjoFile
    # callbacks, which are ui/dict_io.c's on the PSP; ui/ calls VjoPlatform.now_us.
    "local_dict.c:open_file": ["io_open"],
    "local_dict.c:cached_page": ["io_read"],
    "local_dict.c:read_entry": ["io_read"],
    "vjo_local_read_page": ["io_read", "io_close"],
    "local_dict.c:close_dictionaries": ["io_close"],
    "vjo_local_session_close": ["io_close"],
    "rubi_dict_lookup": ["io_now_us"],
    "rubi_readings_step": ["io_now_us"],
    # Rubi's core/sentence_reading.c: the caller's stop callback (VjoReadingStats.stopped: stopper, in the self-test
    # and, named alike, in the UI module: see above), also in parse in case GCC inlines stopping there; parse's trace
    # callback (never set on the PSP: no call); and core/sentence_reading.c's and core/furigana.c's tables of the
    # readings that change with conjugation (kuru, ii, yuku: leaves)
    "sentence_reading.c:stopping": ["stopper"],
    "sentence_reading.c:parse": ["stopper"],
    "sentence_reading.c:word_rubies": ["sentence_reading.c:kuru", "sentence_reading.c:ii", "sentence_reading.c:yuku"],
    "vjo_furigana_rubies": ["furigana.c:kuru", "furigana.c:ii", "furigana.c:yuku"],
    # the dictionary's self-test (ui/dict_selftest.c): its log callback, ui/dicttest/main.c's
    "dict_selftest.c:say": ["log_line"],
    # Rubi for Vita's core/text_rows.c asks the layout for a character's position (VjoTextRows.position): the
    # overlay's ui/layout.c rubi_text_position. Its query is static: by its file, as ui/overlay_shared.c includes it
    # (the lib-only module) or compiled on its own
    "overlay_shared.c:query": ["rubi_text_position"],
    "text_rows.c:query": ["rubi_text_position"],
}
# Recursion the code bounds itself, by the function's .ci title suffix: how many calls of itself may nest inside its
# first one. Any other recursion fails the chain check.
RECURSION = {
    "sentence_reading.c:parse": 4,  # Rubi's MAX_DEPTH (core/sentence_reading.c: parse is called with depth + 1 < 4)
    "sentence_reading.c:fit": 64,   # each call is one character further into a word of at most WORD_MAX (64)
}
INDIRECT_BY_MODULE = {
    "resident": {
        # the preflight reads the partitions through the probe's calls (plugin/probe.c)
        "rubi_preflight": ["query", "total_free", "max_free"],
        "check_candidate": ["query"],
        "load_and_arm": ["total_free"],
        "reap": ["total_free"],
        # the freeze's release steps (plugin/overlay.c's ops)
        "rubi_fz_watchdog": ["op_lock", "op_unlock", "op_ui_alive", "op_ui_priority", "op_main_priority", "op_release",
                             "op_input", "rubi_fz_close"],
        "rubi_fz_close": ["op_lock", "op_unlock", "op_release", "op_input", "op_main_priority"],
        "fz_lock": ["op_lock"],
        "fz_unlock": ["op_unlock"],
        # the intercept's driver calls (plugin/hooks.c)
        "rubi_intercept_apply": ["ic_get", "ic_set"],
        "rubi_intercept_restore": ["ic_set"],
        # the hooks call the original: the firmware's own function (a CFW) or its syscall (the PPSSPP trampoline)
        **{f"hook_{n}": ["firmware"] for n in ("setfb", "wvs", "wvscb", "wv", "wvcb", "wvm", "wvmcb", "peek_pos",
                                                "peek_neg", "read_pos", "read_neg", "peek_pos2", "peek_neg2",
                                                "read_pos2", "read_neg2", "peek_latch", "read_latch")},
        "exit_game_hook": ["firmware"],
        "exit_game_status_hook": ["firmware"],
    },
    "ui": {
        # rubi_ui.prx calls its host (RubiHost, in rubi.prx) through pointers
        **{f: ["host"] for f in ("rubi_ui_thread", "ui_open", "ui_loop", "ui_close", "ui_wait_freeze", "ui_message",
                                 "ui_log", "dump", "draw_pattern", "restore", "ge_idle", "get_frame", "take_buffers",
                                 "free_buffers", "hang_until_abort", "rubi_ui_mem_alloc", "rubi_ui_mem_free")},
    },
}
# The frames of any RubiHost callback's chain in rubi.prx (plugin/overlay.c's h_* functions), the firmware's not
# included: checked on rubi.prx (--host), charged to every rubi_ui.prx chain that calls the host, which then also gets
# FIRMWARE_ALLOWANCE once [a bound the check on rubi.prx keeps true].
HOST_PREFIX = "h_"
HOST_FRAMES = 2048

NODE = re.compile(r'node: \{ title: "([^"]+)" label: "([^"]*)"')
EDGE = re.compile(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"')
SIZE = re.compile(r"\\n(\d+) bytes \((static|dynamic[^)]*)\)")


def symbols(nm: str, elf: Path) -> dict:
    out = subprocess.run([nm, str(elf)], check=True, capture_output=True, text=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2:
            syms[parts[-1]] = parts[-2]
    return syms


def load_callgraph(dirs):
    size, edges, dynamic = {}, {}, set()
    for d in dirs:
        for ci in sorted(Path(d).rglob("*.ci")):
            for line in ci.read_text().splitlines():
                m = NODE.search(line)
                if m:
                    s = SIZE.search(m.group(2))
                    if s:
                        size[m.group(1)] = int(s.group(1))
                        if s.group(2) != "static":
                            dynamic.add(m.group(1))
                m = EDGE.search(line)
                if m:
                    edges.setdefault(m.group(1), set()).add(m.group(2))
    by_name = {}
    for title in size:  # a static function is titled "file.c:name", and calls to it name the same title
        by_name.setdefault(title.split(":")[-1], title)
    return size, edges, dynamic, by_name


def bare(name):
    """A function's name without GCC's clone suffixes (parse.isra.0 -> parse)."""
    return re.sub(r"\.(isra|part|constprop|cold|lto_priv)(\.\d+)?", "", name)


def indirect_targets(caller):
    """INDIRECT's targets for the function titled caller ("path/file.c:name" for a static one), or None: an entry named
    by its file and name first, then one by its name alone."""
    b = bare(caller)
    for key, targets in INDIRECT.items():
        if ":" in key and (b.endswith("/" + key) or b == key):
            return targets
    return INDIRECT.get(b.split(":")[-1])


def named(title, name):
    """Whether the function titled title ("path/file.c:fn" for a static one, "fn" for a global) is INDIRECT's name:
    "file.c:fn" (that file's only) or "fn" (any file's)."""
    b = bare(title)
    if ":" in name:
        return b.endswith("/" + name) or b == name
    return b.split(":")[-1] == name


def target_titles(name, graph):
    """Every title of the module's call graph that INDIRECT's target name names (named() above)."""
    return sorted(t for t in graph[0] if named(t, name))


def recursion_limit(title):
    for suffix, limit in RECURSION.items():
        if bare(title).endswith("/" + suffix) or bare(title) == suffix:
            return limit
    return None


# INDIRECT's targets that are not functions of the module (see INDIRECT's comment)
PSEUDO_TARGETS = ("firmware", "host")


def worst_chain(fn, graph, stack=()):
    """(bytes of our frames, calls the firmware, path) of the deepest chain from fn."""
    size, edges, _, by_name = graph
    title = fn if fn in size else by_name.get(fn, fn)
    if fn == "host":
        return HOST_FRAMES, True, [f"host (rubi.prx's RubiHost callbacks: at most {HOST_FRAMES} B of frames)"]
    if title == "__indirect_call":
        targets = indirect_targets(stack[-1]) if stack else None
        if targets is None:
            raise ValueError("an indirect call not in check_psp.py's INDIRECT: " + " -> ".join(stack))
        best, firmware = (0, False, []), False
        for target in targets:
            titles = [target] if target in PSEUDO_TARGETS else target_titles(target, graph)
            if not titles:
                raise ValueError(f"INDIRECT's target {target} is no function of this module (it would count as 0 B): "
                                 + " -> ".join(stack))
            for t in titles:  # the deepest of the functions it may name; the firmware if any of them calls it
                d, fw, p = worst_chain(t, graph, stack)
                firmware = firmware or fw
                if d >= best[0]:
                    best = (d, fw, p)
        return best[0], firmware, best[2]
    if title in stack:
        limit = recursion_limit(title)
        if limit is None:
            raise ValueError("recursion: " + " -> ".join(stack + (title,)))
        if stack.count(title) > limit:
            return 0, False, []  # the code does not nest it deeper (RECURSION)
    if title not in size:
        return 0, True, [f"{fn} (firmware or external)"]
    best = (0, False, [])
    firmware = False
    for callee in sorted(edges.get(title, ())):
        d, fw, p = worst_chain(callee, graph, stack + (title,))
        firmware = firmware or fw
        if d > best[0]:
            best = (d, fw, p)
    return size[title] + best[0], firmware, [f"{title} {size[title]} B"] + best[2]


def entries_from_source(d: Path, module: str = "resident") -> list:
    """The thread entries the code declares (see the docstring)."""
    entries = [f"module_start={START_STACK[module]}", f"module_stop={MODULE_STOP_STACK}"]
    for c in sorted(d.glob("*.c")):
        for fn, stack in THREAD_CREATE.findall(c.read_text("utf-8", "replace")):
            entries.append(f"{fn}={stack}")
    return entries


def check_entries(entries, su_dirs, budget) -> tuple:
    """(errors, report lines) of the deepest stack chain from each FUNCTION=LIMIT entry."""
    errors, lines = [], []
    graph = load_callgraph(su_dirs)
    if not graph[0]:
        return ["no -fcallgraph-info .ci files found for the stack chains"], lines
    for spec in entries:
        fn, _, lim = spec.partition("=")
        lim_bytes = int(lim) if lim.isdigit() else budget[lim]
        if fn not in graph[0] and fn not in graph[3]:
            errors.append(f"{fn}: no such function in the .ci files (an entry must be checked, not counted as 0 B)")
            continue
        try:
            ours, fw, path = worst_chain(fn, graph)
        except ValueError as e:
            errors.append(f"{fn}: {e}")
            continue
        total = ours + (FIRMWARE_ALLOWANCE if fw else 0)
        lines.append(f"  chain {fn}: {ours} B of ours{' + %d B for the firmware' % FIRMWARE_ALLOWANCE if fw else ''} = "
                     f"{total} B of {lim_bytes} B\n    " + "\n    ".join(path))
        if total > lim_bytes:
            errors.append(f"{fn}: its deepest chain needs {total} B, more than its {lim_bytes} B stack")
    return errors, lines


def check_hooks(su_dirs, prefix=HOOK_PREFIX, limit=HOOK_FRAME_MAX) -> tuple:
    """(errors, report lines): every hook and everything it calls keeps each frame within limit."""
    size, edges, _, by_name = graph = load_callgraph(su_dirs)
    errors, lines = [], []
    hooks = sorted(t for t in size if t.split(":")[-1].startswith(prefix))
    for h in hooks:
        seen, todo, worst = set(), [h], (0, h)
        while todo:
            t = todo.pop()
            if t in seen:
                continue
            seen.add(t)
            if t == "__indirect_call" or t not in size:
                continue
            worst = max(worst, (size[t], t))
            if size[t] > limit:
                errors.append(f"hook {h.split(':')[-1]}: {t} has a {size[t]} B frame, over the hooks' {limit} B")
            for c in edges.get(t, ()):
                todo.append(c if c in size else by_name.get(c, c))
        try:
            ours, fw, path = worst_chain(h, graph)
        except ValueError as e:
            errors.append(f"hook {h}: {e}")
            continue
        lines.append(f"  hook {h.split(':')[-1]}: largest frame {worst[0]} B ({worst[1]}), deepest chain {ours} B of ours")
    if not hooks:
        lines.append(f"  no {prefix}* functions")
    return errors, lines


def host_assignments(root: Path = ROOT) -> dict:
    """field -> function for every RubiHost function pointer plugin/overlay.c sets (include/rubi_api.h's fields)."""
    api = (root / "include" / "rubi_api.h").read_text()
    fields = set(re.findall(r"\(\*(\w+)\)\s*\(", api[api.index("typedef struct RubiHost"):]))
    src = (root / "plugin" / "overlay.c").read_text()
    found = dict(re.findall(r"\bhost\.(\w+)\s*=\s*([A-Za-z_]\w*)\s*;", src))  # assignments
    m = re.search(r"static RubiHost host = \{(.*?)\};", src, re.S)  # and the static initializer
    if m:
        found.update(re.findall(r"\.(\w+)\s*=\s*([A-Za-z_]\w*)\s*,", m.group(1)))
    return {f: fn for f, fn in found.items() if f in fields}


def check_host(su_dirs) -> tuple:
    """(errors, report lines): every RubiHost callback is an h_* function, and its frames are within HOST_FRAMES."""
    graph = load_callgraph(su_dirs)
    errors, lines, worst = [], [], (0, "")
    assigned = host_assignments()
    for field, fn in sorted(assigned.items()):
        if not fn.startswith(HOST_PREFIX):
            errors.append(f"RubiHost.{field} = {fn}: a RubiHost callback must be named {HOST_PREFIX}* (its chain is "
                          "checked against the UI module's host allowance)")
    for t in sorted(t for t in graph[0] if t.split(":")[-1].startswith(HOST_PREFIX)):
        try:
            ours, _, _ = worst_chain(t, graph)
        except ValueError as e:
            errors.append(f"host callback {t}: {e}")
            continue
        worst = max(worst, (ours, t))
        if ours > HOST_FRAMES:
            errors.append(f"host callback {t}: its chain needs {ours} B of frames, more than the {HOST_FRAMES} B the UI "
                          "module's checks charge for a host call")
    if not worst[1]:
        errors.append(f"no {HOST_PREFIX}* RubiHost callbacks found")
    lines.append(f"  RubiHost callbacks: {len(assigned)} set, deepest {worst[0]} B of frames ({worst[1]}), "
                 f"{HOST_FRAMES} B charged to the UI")
    return errors, lines


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--module", nargs=2, action="append", metavar=("NAME", "ELF"), required=True)
    ap.add_argument("--su", action="append", default=[], help="directory with the module's .su and .ci files")
    ap.add_argument("--entry", action="append", default=[], help="FUNCTION=LIMIT (bytes or a budget header name)")
    ap.add_argument("--src", action="append", default=[], help="a source directory whose thread entries to check")
    ap.add_argument("--hooks", action="store_true", help=f"check the {HOOK_PREFIX}* functions' frames (resident)")
    ap.add_argument("--host", action="store_true", help=f"check the {HOST_PREFIX}* RubiHost callbacks' chains (resident)")
    ap.add_argument("--nm", default=shutil.which("psp-nm") or "psp-nm")
    args = ap.parse_args()
    budget = parse_budget(ROOT / "include" / "rubi_ledger_budget.h")
    errors = []
    if len({name for name, _ in args.module}) > 1:
        errors.append("one module per call: the indirect calls, frame limits and entries are the module's own")
    INDIRECT.update(INDIRECT_BY_MODULE.get(args.module[0][0], {}))
    for name, elf in args.module:
        syms = symbols(args.nm, Path(elf))
        prx = Path(elf).with_suffix(".prx")
        blob = prx.read_bytes() if prx.exists() else Path(elf).read_bytes()
        for export, nid in {**SYSLIB_NIDS, **SYSLIB_EXTRA.get(name, {})}.items():
            if nid.to_bytes(4, "little") not in blob:
                errors.append(f"{name}: {prx.name if prx.exists() else elf} does not export {export} (NID 0x{nid:08X})")
        libs = sorted(s[len("__stub_module_"):] for s in syms if s.startswith("__stub_module_"))
        print(f"  {name} ({elf}) imports: {', '.join(libs) or 'nothing'}")
        for lib in libs:
            if lib not in ALLOWED[name]:
                errors.append(f"{name}: imports {lib}, which is not allowed for this module")
        for s in sorted(NEWLIB & set(syms)):
            if syms[s] in ("T", "t", "D", "d", "B", "b"):
                errors.append(f"{name}: defines {s}: newlib is linked in (kernel modules use the kernel's libc)")
    limit = FRAME_MAX[args.module[0][0]]
    biggest = (0, "")
    for d in args.su:
        for su in sorted(Path(d).rglob("*.su")):
            for line in su.read_text().splitlines():
                parts = line.rsplit(None, 2)
                if len(parts) != 3:
                    continue
                where, size, kind = parts
                size = int(size)
                if "dynamic" in kind:
                    errors.append(f"{where}: a dynamic stack frame ({kind})")
                if size > limit:
                    errors.append(f"{where}: a {size} B stack frame, over {limit} B")
                biggest = max(biggest, (size, where))
    if args.su:
        print(f"  biggest stack frame {biggest[0]} B ({biggest[1]}), limit {limit} B")
    entries = list(args.entry)
    for d in args.src:
        entries += entries_from_source(Path(d), args.module[0][0])
    if entries:
        chain_errors, lines = check_entries(list(dict.fromkeys(entries)), args.su, budget)
        errors += chain_errors
        for line in lines:
            print(line)
    if args.hooks:
        hook_errors, lines = check_hooks(args.su)
        errors += hook_errors
        for line in lines:
            print(line)
    if args.host:
        host_errors, lines = check_host(args.su)
        errors += host_errors
        for line in lines:
            print(line)
    for e in errors:
        print(f"ERROR {e}")
    print("psp checks: " + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
