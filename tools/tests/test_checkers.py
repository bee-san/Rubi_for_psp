#!/usr/bin/env python3
"""The gate's checkers catch what they must (run by ctest as `checkers`)."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUDGET = (ROOT / "include" / "rubi_ledger_budget.h").read_text()


def edit(a: str, b: str) -> str:
    """The budget header with a replaced by b; a must be there, so a rename cannot silently empty a test."""
    assert a in BUDGET, f"fixture target missing from the budget header: {a!r}"
    return BUDGET.replace(a, b)


def ledger(root: Path) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, str(ROOT / "tools" / "check_ledger.py"), "--root", str(root)],
                          capture_output=True, text=True)


def tree(budget: str, files: dict) -> Path:
    t = Path(tempfile.mkdtemp(prefix="rubi-ledger-"))
    (t / "include").mkdir()
    (t / "include" / "rubi_ledger_budget.h").write_text(budget)
    for rel, text in files.items():
        (t / rel).parent.mkdir(parents=True, exist_ok=True)
        (t / rel).write_text(text)
    return t


def main() -> int:
    fails = 0

    def expect(cond, what, out=""):
        nonlocal fails
        if not cond:
            fails += 1
            print(f"FAIL {what}\n{out}")

    r = ledger(ROOT)
    expect(r.returncode == 0 and "ledger: PASS" in r.stdout, "the repository's ledger passes", r.stdout + r.stderr)
    t = tree(BUDGET, {"plugin/hooks.c": "void f(void) { int u = sceKernelAllocPartitionMemory(2, \"x\", 0, 4096, 0); (void)u; }\n",
                      "plugin/mem.c": "void g(void) { sceKernelCreateThread(\"t\", 0, 0, 0, 0, 0); }\n",
                      "ui/x.c": "/* malloc( in a comment is fine */ const char *s = \"malloc(\";\n"})
    r = ledger(t)
    expect(r.returncode == 1 and "plugin/hooks.c:1: sceKernelAllocPartitionMemory outside" in r.stdout,
           "an allocation outside the wrappers fails", r.stdout)
    expect("ERROR plugin/mem.c" not in r.stdout, "the wrapper's own call is allowed", r.stdout)
    expect("ui/x.c" not in r.stdout, "comments and strings are not calls", r.stdout)
    over = edit("#define RUBI_LIMIT_GAME RUBI_PAGE", "#define RUBI_LIMIT_GAME 1024u")
    r = ledger(tree(over, {}))
    expect(r.returncode == 1 and "pool game: worst case 4,096 B exceeds its limit 1,024 B" in r.stdout,
           "a pool over its limit fails", r.stdout)
    neg = edit("#define RUBI_BUDGET_XO_MODEL 819792u", "#define RUBI_BUDGET_XO_MODEL 100u")
    r = ledger(tree(neg, {}))
    expect(r.returncode == 1 and "RUBI_CHECK_OCR_IS_LARGEST_JOB is" in r.stdout, "a negative RUBI_CHECK_ fails", r.stdout)
    bad = edit("#define RUBI_LIMIT_GAME RUBI_PAGE", "#define RUBI_LIMIT_GAME sizeof(int)")
    r = ledger(tree(bad, {}))
    expect(r.returncode != 0, "non-arithmetic budget expressions are rejected", r.stdout + r.stderr)
    # the text scan: a split line, a macro, a pool creator and the compat/ directory are all caught
    for rel, text in [("plugin/a.c", "void f(void) { sceKernelAllocPartitionMemory\n (2, 0, 0, 1, 0); }\n"),
                      ("plugin/b.c", "#define GRAB sceKernelAllocPartitionMemory\n"),
                      ("plugin/c.c", "void g(void) { sceKernelCreateMsgPipe(0, 2, 0, 0, 0); sceKernelLoadModuleByID(1, 0, 0); }\n"),
                      ("compat/d.c", "void h(void) { sceKernelAllocPartitionMemory(1, 0, 0, 1, 0); }\n")]:
        r = ledger(tree(BUDGET, {rel: text}))
        expect(r.returncode == 1 and rel in r.stdout, f"{rel} is caught", r.stdout)
    # the object scan (what the linker sees): an object other than mem.o that references an allocator fails
    t = Path(tempfile.mkdtemp(prefix="rubi-objs-"))
    (t / "x.c").write_text("int sceKernelAllocPartitionMemory(int, const char *, int, unsigned, void *);\n"
                           "int use(void) { return sceKernelAllocPartitionMemory(1, \"x\", 0, 16, 0); }\n")
    for name in ("shared.o", "mem.o"):
        subprocess.run(["cc", "-c", str(t / "x.c"), "-o", str(t / name)], check=True)
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "check_ledger.py"), "--objects", f"resident={t}", "--nm", "nm"],
                       capture_output=True, text=True)
    expect(r.returncode == 1 and "shared.o: references sceKernelAllocPartitionMemory" in r.stdout
           and "mem.o:" not in r.stdout.split("ERROR", 1)[-1].split("shared.o")[0], "the object scan", r.stdout)
    # the derived pool sums: a kernel item missing from RUBI_WORST_KERNEL fails
    extra = edit("#define RUBI_BUDGET_K_FIRMWARE", "#define RUBI_BUDGET_K_NEW 1024u\n#define RUBI_BUDGET_K_FIRMWARE")
    r = ledger(tree(extra, {}))
    expect(r.returncode == 1 and "RUBI_WORST_KERNEL is" in r.stdout, "an item missing from a pool's sum fails", r.stdout)
    # the wrappers' item tables: a literal budget, a row of another pool, and two items on one row all fail
    for table, want in [('{"x", RUBI_POOL_KERNEL, 40u * 1024u},', "not one RUBI_BUDGET_K_* row"),
                        ('{"x", RUBI_POOL_KERNEL, RUBI_BUDGET_XB_FONT},', "not one RUBI_BUDGET_K_* row"),
                        ('{"a", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MAIN_STACK}, {"b", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MAIN_STACK},',
                         "share the row RUBI_BUDGET_K_MAIN_STACK")]:
        r = ledger(tree(BUDGET, {"plugin/mem.c": "static const RubiLedgerItem items[] = {" + table + "};\n"}))
        expect(r.returncode == 1 and want in r.stdout, f"the item table check: {want}", r.stdout)
    r = ledger(tree(BUDGET, {"plugin/mem.c": 'static const RubiLedgerItem items[] = {{"m", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MODULE},'
                                             ' {"s", RUBI_POOL_KERNEL, RUBI_BUDGET_K_MAIN_STACK}};\n'}))
    expect(r.returncode == 0, "a correct item table passes", r.stdout)
    # the link map: an object outside the scanned directory that references an allocator, and a non-stub archive member
    t = Path(tempfile.mkdtemp(prefix="rubi-map-"))
    (t / "plugin").mkdir()
    (t / "compat").mkdir()
    (t / "x.c").write_text("int sceKernelAllocPartitionMemory(int, const char *, int, unsigned, void *);\n"
                           "int use(void) { return sceKernelAllocPartitionMemory(1, \"x\", 0, 16, 0); }\n")
    (t / "y.c").write_text("int harmless(void) { return 1; }\n")
    subprocess.run(["cc", "-c", str(t / "x.c"), "-o", str(t / "compat" / "x.o")], check=True)
    subprocess.run(["cc", "-c", str(t / "y.c"), "-o", str(t / "y.o")], check=True)
    subprocess.run(["ar", "rc", str(t / "libpspsdk.a"), str(t / "y.o")], check=True)
    subprocess.run(["ar", "rc", str(t / "libpspkernel.a"), str(t / "y.o")], check=True)
    (t / "plugin" / "rubi.map").write_text(f"LOAD ../compat/x.o\n{t}/libpspsdk.a(y.o)\n{t}/libpspkernel.a(y.o)\n")
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "check_ledger.py"), "--map", f"resident={t / 'plugin' / 'rubi.map'}",
                        "--nm", "nm", "--ar", "ar"], capture_output=True, text=True)
    expect(r.returncode == 1 and "compat/x.o: references sceKernelAllocPartitionMemory" in r.stdout
           and "libpspsdk.a(y.o): an archive member that is not an import stub" in r.stdout
           and "libpspkernel.a(y.o)" not in r.stdout, "the link map check", r.stdout + r.stderr)
    # the debug probe's phase of the extra pool: it is counted, and one larger than an open becomes the worst case
    probe = edit("#define RUBI_BUDGET_XP_READ_BUF (64u * RUBI_KIB)", "#define RUBI_BUDGET_XP_READ_BUF (2048u * RUBI_KIB)")
    r = ledger(tree(probe, {}))
    expect(r.returncode == 1 and "RUBI_WORST_EXTRA is 2410827, but its items add up to 2,740,224 B" in r.stdout
           and "RUBI_CHECK_PROBE_WITHIN_OPEN is" in r.stdout, "a probe phase larger than an open fails", r.stdout)
    r = ledger(tree(BUDGET, {"plugin/mem.c": 'static const RubiLedgerItem items[] = {{"p", RUBI_POOL_EXTRA, RUBI_BUDGET_XP_FRAME},'
                                             ' {"q", RUBI_POOL_KERNEL, RUBI_BUDGET_XP_MODULE}};\n'}))
    expect(r.returncode == 1 and "'q' (RUBI_POOL_KERNEL) has budget 'RUBI_BUDGET_XP_MODULE'" in r.stdout
           and "'p'" not in r.stdout, "an XP row backs an extra item, never a kernel one", r.stdout)
    # a built module over its declared size: the probe module's row, its symbols from a stand-in nm (40,000 B to _end)
    t = Path(tempfile.mkdtemp(prefix="rubi-mod-"))
    (t / "m.elf").write_bytes(b"\x7fELF")
    (t / "nm").write_text("#!/bin/sh\necho '00000000 A __executable_start'\necho '00009c40 B _end'\n")
    (t / "nm").chmod(0o755)
    small = edit("#define RUBI_BUDGET_XP_MODULE (320u * RUBI_KIB)", "#define RUBI_BUDGET_XP_MODULE (16u * RUBI_KIB)")
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "check_ledger.py"), "--root", str(tree(small, {})),
                        "--module", f"probe={t / 'm.elf'}", "--nm", str(t / "nm")], capture_output=True, text=True)
    expect(r.returncode == 1 and "module probe" in r.stdout and "needs 40,192 B, more than its declared 16,384 B"
           in r.stdout, "a module over its declared size fails", r.stdout + r.stderr)
    r = subprocess.run([sys.executable, str(ROOT / "tools" / "check_ledger.py"), "--module", f"probe={t / 'm.elf'}",
                        "--nm", str(t / "nm")], capture_output=True, text=True)
    expect(r.returncode == 0 and "probe" in r.stdout and "40,192 B" in r.stdout, "a module within its declared size passes",
           r.stdout + r.stderr)
    # the stack chains (tools/check_psp.py): a missing entry, a chain over its limit, recursion, an unlisted indirect call
    sys.path.insert(0, str(ROOT / "tools"))
    import check_psp  # noqa: E402
    ci = Path(tempfile.mkdtemp(prefix="rubi-ci-"))

    def node(name, size):
        return f'node: {{ title: "{name}" label: "{name}\\nx.c:1:1\\n{size} bytes (static)" }}\n'

    def edge(a, b):
        return f'edge: {{ sourcename: "{a}" targetname: "{b}" label: "x.c:1:1" }}\n'
    (ci / "x.ci").write_text("graph: { title: \"x.c\"\n" + node("entry", 100) + node("deep", 900) + node("loop_a", 8)
                             + node("loop_b", 8) + node("ind", 8) + edge("entry", "deep") + edge("deep", "sceIoOpen")
                             + edge("loop_a", "loop_b") + edge("loop_b", "loop_a") + edge("ind", "__indirect_call") + "}\n")
    budget = {"RUBI_STACK_RESIDENT": 8192}
    errs, lines = check_psp.check_entries(["entry=4096"], [ci], budget)
    expect(not errs and "1000 B of ours + 2048 B for the firmware = 3048 B" in lines[0], "a chain within its stack", str(lines))
    errs, _ = check_psp.check_entries(["entry=2048"], [ci], budget)
    expect(any("more than its 2048 B stack" in e for e in errs), "a chain over its stack", str(errs))
    errs, _ = check_psp.check_entries(["missing=8192"], [ci], budget)
    expect(any("no such function" in e for e in errs), "a missing entry fails", str(errs))
    errs, _ = check_psp.check_entries(["loop_a=8192"], [ci], budget)
    expect(any("recursion" in e for e in errs), "recursion fails", str(errs))
    errs, _ = check_psp.check_entries(["ind=8192"], [ci], budget)
    expect(any("indirect call" in e for e in errs), "an unlisted indirect call fails", str(errs))
    # an INDIRECT entry named by file and name is that file's static function only, not another's of the same name
    (ci / "y.ci").write_text("graph: { title: \"y.c\"\n" + node("dir/a.c:helper", 16) + node("dir/b.c:helper", 16)
                             + node("dir/a.c:target", 40) + node("use_a", 8) + node("use_b", 8)
                             + edge("use_a", "dir/a.c:helper") + edge("use_b", "dir/b.c:helper")
                             + edge("dir/a.c:helper", "__indirect_call") + edge("dir/b.c:helper", "__indirect_call") + "}\n")
    saved = dict(check_psp.INDIRECT)
    check_psp.INDIRECT["a.c:helper"] = ["dir/a.c:target"]
    try:
        errs, lines = check_psp.check_entries(["use_a=8192"], [ci], budget)
        expect(not errs and "64 B of ours" in lines[0], "a file's static function by its INDIRECT entry", str(errs + lines))
        errs, _ = check_psp.check_entries(["use_b=8192"], [ci], budget)
        expect(any("indirect call" in e for e in errs), "another file's function of that name is not listed",
               str(errs))
        # the file part matches a whole file name (xa.c is not a.c), and a GCC clone is its function
        expect(check_psp.indirect_targets("dir/xa.c:helper") is None, "xa.c:helper is not a.c:helper")
        expect(check_psp.indirect_targets("dir/a.c:helper.isra.0") == ["dir/a.c:target"],
               "a.c:helper.isra.0 is a.c:helper")
        # a listed target the module has no function of fails (it would count as 0 B)
        check_psp.INDIRECT["a.c:helper"] = ["nowhere"]
        errs, _ = check_psp.check_entries(["use_a=8192"], [ci], budget)
        expect(any("no function of this module" in e for e in errs), "a missing INDIRECT target fails", str(errs))
        # a target named by its name alone counts as the deepest function of that name; named with its file, only that
        (ci / "w.ci").write_text("graph: { title: \"w.c\"\n" + node("dir/p.c:leaf", 24) + node("dir/q.c:leaf", 200)
                                 + node("dir/r.c:leaf", 16)  # the deepest neither first nor last
                                 + node("dir/p.c:caller", 8) + node("use_p", 8) + edge("use_p", "dir/p.c:caller")
                                 + edge("dir/p.c:caller", "__indirect_call") + "}\n")
        check_psp.INDIRECT["p.c:caller"] = ["leaf"]
        errs, lines = check_psp.check_entries(["use_p=8192"], [ci], budget)
        expect(not errs and "216 B of ours" in lines[0], "a bare target takes the deepest of its names (8 + 8 + 200)",
               str(errs + lines))
        (ci / "v.ci").write_text("graph: { title: \"v.c\"\n" + edge("dir/r.c:leaf", "sceIoRead") + "}\n")
        errs, lines = check_psp.check_entries(["use_p=8192"], [ci], budget)
        expect(not errs and "216 B of ours + 2048 B for the firmware" in lines[0],
               "a shallower function of that name that calls the firmware still adds the allowance", str(errs + lines))
        (ci / "v.ci").unlink()
        check_psp.INDIRECT["p.c:caller"] = ["p.c:leaf"]
        expect(not check_psp.named("dir/xp.c:leaf", "p.c:leaf"), "xp.c:leaf is not the target p.c:leaf")
        expect(check_psp.named("dir/p.c:leaf.isra.0", "p.c:leaf") and check_psp.named("dir/p.c:leaf.isra.0", "leaf"),
               "a clone of p.c:leaf is the target p.c:leaf and leaf")
        errs, lines = check_psp.check_entries(["use_p=8192"], [ci], budget)
        expect(not errs and "40 B of ours" in lines[0], "a target named with its file is that file's (8 + 8 + 24)",
               str(errs + lines))
    finally:
        check_psp.INDIRECT.clear()
        check_psp.INDIRECT.update(saved)
    # a recursion RECURSION bounds: at most limit calls nested in the first; any other recursion still fails
    (ci / "z.ci").write_text("graph: { title: \"z.c\"\n" + node("dir/sentence_reading.c:parse", 100)
                             + node("start_parse", 8) + edge("start_parse", "dir/sentence_reading.c:parse")
                             + edge("dir/sentence_reading.c:parse", "dir/sentence_reading.c:parse") + "}\n")
    errs, lines = check_psp.check_entries(["start_parse=8192"], [ci], budget)
    expect(not errs and "508 B of ours" in lines[0], "a bounded recursion counts its frames (5 x 100 + 8)",
           str(errs + lines))
    src = Path(tempfile.mkdtemp(prefix="rubi-src-"))
    (src / "m.c").write_text('th = rubi_thread_create(RUBI_ITEM_X, "RubiX", rubi_x_main, 0x77, RUBI_STACK_RESIDENT);\n'
                             'th = rubi_thread_create_in(RUBI_ITEM_Y, "RubiY", y_main, PRIO, RUBI_STACK_PROBE_THREAD, pid);\n'
                             'SceUID rubi_thread_create_in(int item, const char *name, SceKernelThreadEntry e, int p, int s, int d)\n')
    got = check_psp.entries_from_source(src)
    expect("rubi_x_main=RUBI_STACK_RESIDENT" in got and "module_stop=4096" in got, "entries from the code", str(got))
    expect("y_main=RUBI_STACK_PROBE_THREAD" in got and len(got) == 4, "rubi_thread_create_in's entry, not its definition",
           str(got))
    print("checkers: " + ("FAIL" if fails else "PASS"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
