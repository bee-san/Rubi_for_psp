#!/usr/bin/env python3
"""The memory ledger's check (docs/design.md §3.5, AGENTS.md memory rule 5).

Fails when:
  - a source file outside the wrappers calls an allocator, creates a thread or loads a module;
  - a pool's worst case (RUBI_WORST_<POOL>) exceeds its limit (RUBI_LIMIT_<POOL>);
  - a built module needs more memory than its declared size (page-rounded `_end`, from psp-nm).
Prints the table either way.

  python3 tools/check_ledger.py [--module resident=build/psp/release/rubi.elf ...] [--nm psp-nm]
"""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCES = ["plugin", "ui", "core"]
WRAPPERS = {"plugin/mem.c", "ui/mem.c"}
CALLS = [
    "sceKernelAllocPartitionMemory", "sceKernelCreateThread", "sceKernelLoadModule", "sceKernelLoadModuleBuffer",
    "sceKernelLoadModuleWithApitype2", "sceKernelCreateFpl", "sceKernelCreateVpl", "sceKernelCreateHeap",
    "sceKernelAllocHeapMemory", "malloc", "calloc", "realloc", "memalign", "kuKernelLoadModule",
]
CALL_RE = re.compile(r"(?<![A-Za-z0-9_])(" + "|".join(map(re.escape, CALLS)) + r")\s*\(")
POOLS = ["KERNEL", "GAME", "EXTRA"]
MODULES = {"resident": "RUBI_MODULE_RESIDENT_DECLARED", "ui": "RUBI_MODULE_UI_DECLARED"}
PAGE = 4096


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


ROUND = 256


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
    ap.add_argument("--nm", default=shutil.which("psp-nm") or "psp-nm")
    ap.add_argument("--root", type=Path, default=ROOT, help="the source tree (tests use a fixture)")
    args = ap.parse_args()
    v = parse_budget(args.root / "include" / "rubi_ledger_budget.h")
    errors = []

    print("  pool        worst case        limit     headroom")
    for pool in POOLS:
        worst, limit = v[f"RUBI_WORST_{pool}"], v[f"RUBI_LIMIT_{pool}"]
        print(f"  {pool.lower():8} {worst:13,} {limit:12,} {limit - worst:12,}")
        if worst > limit:
            errors.append(f"pool {pool.lower()}: worst case {worst:,} B exceeds its limit {limit:,} B")

    checks = {k: val for k, val in v.items() if k.startswith("RUBI_CHECK_")}
    for name, val in sorted(checks.items()):
        print(f"  {name} = {val:,}")
        if val < 0:
            errors.append(f"{name} is {val:,}: the inequality it states does not hold")

    sites = scan_sources(args.root)
    print(f"\n  allocation sites: {sum(1 for s in sites if s[3])} in the wrappers")
    for rel, n, call, ok in sites:
        if not ok:
            errors.append(f"{rel}:{n}: {call} outside the ledger's wrappers ({', '.join(sorted(WRAPPERS))})")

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
