#!/usr/bin/env python3
"""The gate's checkers catch what they must (run by ctest as `checkers`)."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUDGET = (ROOT / "include" / "rubi_ledger_budget.h").read_text()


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
    over = BUDGET.replace("#define RUBI_LIMIT_GAME RUBI_PAGE", "#define RUBI_LIMIT_GAME 1024u")
    r = ledger(tree(over, {}))
    expect(r.returncode == 1 and "pool game: worst case 4,096 B exceeds its limit 1,024 B" in r.stdout,
           "a pool over its limit fails", r.stdout)
    neg = BUDGET.replace("#define RUBI_BUDGET_OCR_MODEL 819792u", "#define RUBI_BUDGET_OCR_MODEL 100u")
    r = ledger(tree(neg, {}))
    expect(r.returncode == 1 and "RUBI_CHECK_OCR_IS_LARGEST_JOB is" in r.stdout, "a negative RUBI_CHECK_ fails", r.stdout)
    bad = BUDGET.replace("#define RUBI_LIMIT_GAME RUBI_PAGE", "#define RUBI_LIMIT_GAME sizeof(int)")
    r = ledger(tree(bad, {}))
    expect(r.returncode != 0, "non-arithmetic budget expressions are rejected", r.stdout + r.stderr)
    print("checkers: " + ("FAIL" if fails else "PASS"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
