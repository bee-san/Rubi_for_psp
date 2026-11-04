#!/usr/bin/env python3
"""The memory ledger's check (docs/design.md §3.5, AGENTS.md memory rule 5).

Fails when:
  - a pool's worst case, derived from the budget header's naming rule (RUBI_BUDGET_K_*, _G_*, _XB_*, _XO_*, _XR_*,
    _XP_*), differs from the header's RUBI_WORST_<POOL> or exceeds RUBI_LIMIT_<POOL>;
  - a RUBI_CHECK_* value is negative;
  - a source file compiled into a module calls an allocator, a pool creator, a thread creator or a module loader
    outside the wrappers (a text scan, for line numbers);
  - an object linked into a module references such a function and is not a wrapper (--objects: every object of the
    module's directory, so split lines, macros and the submodules' code compiled through it are covered; --map: every
    object and archive member the link map says the linker used, from any directory or library);
  - an archive member other than an import stub or modinfo.o is linked in (its stack frames are in no .su file);
  - a wrapper's item table (plugin/mem.c, ui/mem.c) names a budget that is not exactly one RUBI_BUDGET_<P>_* row of
    the item's pool, or two items share a row (the pool's derived worst case would miss one);
  - a built module's load peak (the larger of its PRX file and its text + data + bss, rounded to 256 B) exceeds its
    declared size.
Prints the table either way.

  python3 tools/check_ledger.py [--module resident=build/psp/release/rubi.elf ...] [--objects resident=plugin ...]
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCES = ["plugin", "ui", "core", "compat", "include", "probe"]  # every directory of ours compiled into a module
WRAPPERS = {"plugin/mem.c", "ui/mem.c"}
WRAPPER_OBJECTS = {"mem.o"}
# Functions that take memory from a partition, create a pool or a thread, or load a module (pspsdk's names).
ALLOC_NAME = (r"sceKernel(Alloc\w*|Allocate\w*|Create(Thread|Fpl|Vpl|Heap|MsgPipe|Mbx)\w*|LoadModule\w*|"
              r"StartModule\w*|ExtendThreadStack|ExtendKernelStack)|kuKernelLoadModule\w*|sctrl\w*LoadModule\w*|"
              r"pspSdkLoadStartModule\w*|_?malloc(_r)?|calloc|realloc|memalign|_sbrk(_r)?")
# Libraries whose members may be linked without a stack check: import stubs (a jump to a syscall, no frame) and the
# module info object.
STUB_LIBRARY = re.compile(r"^lib(pspkernel|psp\w+_driver|psp\w+_kernel(_\d+)?|pspmodinfo)\.a$")
POOL_PREFIX = {"RUBI_POOL_KERNEL": ("K",), "RUBI_POOL_GAME": ("G",), "RUBI_POOL_EXTRA": ("XB", "XO", "XR", "XP")}
ITEM_RE = re.compile(r'\{\s*"([^"]*)"\s*,\s*(RUBI_POOL_[A-Z]+)\s*,\s*([^}]*?)\s*\}')
WRAPPER_TABLES = ["plugin/mem.c", "ui/mem.c"]
CALL_RE = re.compile(r"(?<![A-Za-z0-9_])(" + ALLOC_NAME + r")\b")
SYMBOL_RE = re.compile(r"^(" + ALLOC_NAME + r")$")
POOLS = {"KERNEL": ["K"], "GAME": ["G"], "EXTRA": None}
MODULES = {"resident": "RUBI_MODULE_RESIDENT_DECLARED", "ui": "RUBI_MODULE_UI_DECLARED",
           "probe": "RUBI_MODULE_PROBE_DECLARED"}
ROUND = 256


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)


def parse_budget(path: Path) -> dict:
    raw = {}
    lines = path.read_text("utf-8").splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        while line.rstrip().endswith("\\") and i + 1 < len(lines):
            i += 1
            line = line.rstrip()[:-1] + " " + lines[i]
        m = re.match(r"\s*#define\s+(RUBI_[A-Z0-9_]+)\s+(.*)$", line)
        if m:
            value = re.sub(r"/\*.*?\*/", "", m.group(2)).strip()
            if value:  # an empty #define is the header guard
                raw[m.group(1)] = value
        i += 1
    values = {}

    def ev(name, depth=0):
        if name in values:
            return values[name]
        if depth > 32 or name not in raw:
            raise ValueError(f"cannot evaluate {name}")
        expr = raw[name]
        if not re.fullmatch(r"[A-Z0-9_u+\-*/() ]*", expr):
            raise ValueError(f"{name}: only integer arithmetic is allowed: {expr!r}")
        expr = re.sub(r"\b(RUBI_[A-Z0-9_]+)\b", lambda m: str(ev(m.group(1), depth + 1)), expr)
        expr = re.sub(r"(\d+)u\b", r"\1", expr).replace("/", "//")
        values[name] = int(eval(expr, {"__builtins__": {}}, {}))  # noqa: S307 - digits and operators only
        return values[name]

    for name in raw:
        ev(name)
    return values


def derived_worst(v: dict) -> dict:
    """Each pool's worst case from the naming rule (see the header's comment): the extra pool's is an open (the base
    and the larger job set) or the debug build's probe, whichever is larger (they never overlap)."""
    def total(prefix):
        return sum(val for k, val in v.items() if k.startswith("RUBI_BUDGET_" + prefix + "_"))
    return {"KERNEL": total("K"), "GAME": total("G"),
            "EXTRA": max(total("XB") + max(total("XO"), total("XR")), total("XP"))}


def scan_sources(root: Path) -> list:
    sites = []
    for d in SOURCES:
        for p in sorted((root / d).rglob("*.[ch]")) if (root / d).exists() else []:
            rel = p.relative_to(root).as_posix()
            text = strip_comments(p.read_text("utf-8", "replace"))
            for n, line in enumerate(text.splitlines(), 1):
                for m in CALL_RE.finditer(line):
                    sites.append((rel, n, m.group(1), rel in WRAPPERS))
    return sites


def scan_objects(nm: str, directory: Path) -> list:
    """(object, [allocator symbols it references]) for every object a module links, wrappers excluded."""
    hits = []
    for o in sorted(directory.glob("*.o")):
        out = subprocess.run([nm, "-u", str(o)], check=True, capture_output=True, text=True).stdout.split()
        found = sorted({s for s in out if SYMBOL_RE.match(s)})
        if found and o.name not in WRAPPER_OBJECTS:
            hits.append((o, found))
    return hits


def scan_map(nm: str, ar: str, mapfile: Path) -> tuple:
    """(errors, objects, members) for everything the link map says the linker used."""
    text = mapfile.read_text()
    base = mapfile.parent
    objects = [base / m for m in re.findall(r"^LOAD (\S+\.o)$", text, re.M)]
    members = sorted(set(re.findall(r"^(\S+\.a)\((\S+\.o)\)$", text, re.M)))
    errors = []
    for o in objects:
        if not o.exists():
            errors.append(f"{o}: in the link map but not on disk (check the map right after the build)")
            continue
        out = subprocess.run([nm, "-u", str(o)], check=True, capture_output=True, text=True).stdout.split()
        found = sorted({s for s in out if SYMBOL_RE.match(s)})
        if found and o.name not in WRAPPER_OBJECTS:
            errors.append(f"{o}: references {', '.join(found)} outside the wrappers")
    with tempfile.TemporaryDirectory() as t:
        for lib, member in members:
            libname = Path(lib).name
            if not STUB_LIBRARY.match(libname):
                errors.append(f"{libname}({member}): an archive member that is not an import stub or modinfo.o "
                              "(its stack frames are in no .su file and its calls are unchecked)")
            subprocess.run([ar, "x", lib, member], cwd=t, check=True)
            out = subprocess.run([nm, "-u", str(Path(t) / member)], check=True, capture_output=True, text=True).stdout
            found = sorted({s for s in out.split() if SYMBOL_RE.match(s)})
            if found:
                errors.append(f"{libname}({member}): references {', '.join(found)}")
    return errors, len(objects), len(members)


def check_items(root: Path, v: dict) -> tuple:
    """Each wrapper item names exactly one RUBI_BUDGET_<P>_* row of its pool, and no row backs two items."""
    errors, used = [], {}
    for rel in WRAPPER_TABLES:
        p = root / rel
        if not p.exists():
            continue
        for m in ITEM_RE.finditer(p.read_text("utf-8", "replace")):
            name, pool, budget = m.groups()
            ok = re.fullmatch(r"RUBI_BUDGET_([A-Z]+)_[A-Z0-9_]+", budget)
            if not ok or ok.group(1) not in POOL_PREFIX.get(pool, ()) or budget not in v:
                errors.append(f"{rel}: item {name!r} ({pool}) has budget {budget!r}, not one RUBI_BUDGET_"
                              f"{'/'.join(POOL_PREFIX.get(pool, ('?',)))}_* row of the budget header")
            elif budget in used:
                errors.append(f"{rel}: items {used[budget]!r} and {name!r} share the row {budget}")
            used.setdefault(budget, name)
    return errors, len(used)


def module_bytes(nm: str, elf: Path) -> int:
    """A module's load peak: the larger of its PRX file and its text + data + bss (`_end`), rounded up to 256 B, as
    the module manager allocates it [cited: uOFW modulemgr.c:571, :1072; partition.c:562]."""
    out = subprocess.run([nm, str(elf)], check=True, capture_output=True, text=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    if "_end" not in syms:
        raise ValueError(f"{elf}: no _end symbol")
    size = syms["_end"] - syms.get("__executable_start", 0)
    prx = elf.with_suffix(".prx")
    if prx.exists():
        size = max(size, prx.stat().st_size)
    return (size + ROUND - 1) // ROUND * ROUND


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--module", action="append", default=[], help="NAME=ELF, NAME in " + ", ".join(MODULES))
    ap.add_argument("--objects", action="append", default=[], help="NAME=DIR: the objects linked into module NAME")
    ap.add_argument("--map", action="append", default=[], help="NAME=MAPFILE: the module's link map (-Wl,-Map)")
    ap.add_argument("--nm", default=shutil.which("psp-nm") or "psp-nm")
    ap.add_argument("--ar", default=shutil.which("psp-ar") or "psp-ar")
    ap.add_argument("--root", type=Path, default=ROOT, help="the source tree (tests use a fixture)")
    args = ap.parse_args()
    v = parse_budget(args.root / "include" / "rubi_ledger_budget.h")
    errors = []

    derived = derived_worst(v)
    print("  pool        worst case        limit     headroom")
    for pool in POOLS:
        worst, limit = derived[pool], v[f"RUBI_LIMIT_{pool}"]
        print(f"  {pool.lower():8} {worst:13,} {limit:12,} {limit - worst:12,}")
        if worst > limit:
            errors.append(f"pool {pool.lower()}: worst case {worst:,} B exceeds its limit {limit:,} B")
        if v.get(f"RUBI_WORST_{pool}") != worst:
            errors.append(f"RUBI_WORST_{pool} is {v.get(f'RUBI_WORST_{pool}')}, but its items add up to {worst:,} B")

    for name, val in sorted((k, x) for k, x in v.items() if k.startswith("RUBI_CHECK_")):
        print(f"  {name} = {val:,}")
        if val < 0:
            errors.append(f"{name} is {val:,}: the inequality it states does not hold")

    sites = scan_sources(args.root)
    print(f"\n  allocation sites in the sources: {sum(1 for s in sites if s[3])} in the wrappers")
    for rel, n, call, ok in sites:
        if not ok:
            errors.append(f"{rel}:{n}: {call} outside the ledger's wrappers ({', '.join(sorted(WRAPPERS))})")

    item_errors, rows = check_items(args.root, v)
    print(f"  wrapper item tables: {rows} rows named")
    errors += item_errors

    for spec in args.map:
        name, _, m = spec.partition("=")
        map_errors, n_obj, n_mem = scan_map(args.nm, args.ar, Path(m))
        print(f"  {name}: {n_obj} objects and {n_mem} archive members in {m}")
        errors += map_errors

    for spec in args.objects:
        name, _, d = spec.partition("=")
        hits = scan_objects(args.nm, Path(d))
        n = len(list(Path(d).glob("*.o")))
        print(f"  {name}: {n} objects checked in {d}")
        if n == 0:
            errors.append(f"{name}: no objects in {d}")
        for o, found in hits:
            errors.append(f"{o}: references {', '.join(found)} outside the wrappers ({', '.join(sorted(WRAPPER_OBJECTS))})")

    if args.module:
        print("\n  module       load peak (max(file, _end), 256 B)   declared")
    for spec in args.module:
        name, _, elf = spec.partition("=")
        if name not in MODULES:
            errors.append(f"unknown module {name!r}")
            continue
        need, declared = module_bytes(args.nm, Path(elf)), v[MODULES[name]]
        print(f"  {name:10} {need:12,} B {'':14}{declared:10,} B   {elf}")
        if need > declared:
            errors.append(f"module {name} ({elf}) needs {need:,} B, more than its declared {declared:,} B")

    for e in errors:
        print(f"ERROR {e}")
    print("ledger: " + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
