#!/usr/bin/env python3
"""ui/font8.c is what tools/gen_font8.py writes (run by ctest as `font8`)."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main() -> int:
    with tempfile.TemporaryDirectory() as t:
        out = Path(t) / "font8.c"
        subprocess.run([sys.executable, str(ROOT / "tools" / "gen_font8.py"), str(out)], check=True)
        same = out.read_text() == (ROOT / "ui" / "font8.c").read_text()
    print("font8: " + ("PASS" if same else "FAIL: ui/font8.c differs from tools/gen_font8.py's output; regenerate it"))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
