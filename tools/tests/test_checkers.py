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
    print("checkers: " + ("FAIL" if fails else "PASS"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
