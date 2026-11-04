#!/usr/bin/env python3
"""PPSSPP-headless tests of the resident module against fakevn (docs/design.md §14).

Each test makes a fresh HOME with PSP/PLUGINS/rubi/ (the PRX, plugin.ini, config.ini and any seeded files),
boots fakevn's disc folder in PPSSPPHeadless, and checks the files the plugin wrote (log.txt, boot.txt).
PPSSPP figures are emulator figures: these tests check behaviour, never hardware memory or timing.

  python3 tests/ppsspp/run.py --ppsspp PATH --prx build/psp/selftest/rubi.prx --disc fakevn/disc [-k NAME] [--keep DIR]
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

PLUGIN_INI = """[options]
version = 1
type = prx
filename = rubi.prx
name = Rubi for PSP

[games]
ALL = true
"""


class Run:
    def __init__(self, home: Path, rc: int, out: str):
        self.home, self.rc, self.out = home, rc, out
        self.dir = home / ".ppsspp" / "PSP" / "PLUGINS" / "rubi"

    def text(self, name: str) -> str:
        p = self.dir / name
        return p.read_text("utf-8", "replace") if p.exists() else ""


def boot(args, seed: dict, timeout_s: int = 30) -> Run:
    home = Path(tempfile.mkdtemp(prefix="rubi-ppsspp-"))
    d = home / ".ppsspp" / "PSP" / "PLUGINS" / "rubi"
    d.mkdir(parents=True)
    shutil.copy(args.prx, d / "rubi.prx")
    (d / "plugin.ini").write_text(PLUGIN_INI)
    (d / "config.ini").write_text("enabled = on\n")
    for name, content in seed.items():
        (d / name).write_text(content)
    cmd = [str(args.ppsspp), f"--timeout={timeout_s}", str(Path(args.disc).resolve())]
    p = subprocess.run(cmd, env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout_s + 60)
    return Run(home, p.returncode, p.stdout.decode("utf-8", "replace"))


def boot_fields(line: str) -> dict:
    return dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)


def check(cond, msg, run: Run):
    if not cond:
        raise AssertionError(f"{msg}\n--- log.txt\n{run.text('log.txt')}\n--- boot.txt\n{run.text('boot.txt')}")


def test_normal_start(args):
    """A first start: normal mode, the game identified, the partitions probed, stage ok reached."""
    r = boot(args, {})
    log, rec = r.text("log.txt"), r.text("boot.txt")
    check("Rubi for PSP" in log and "game FAKE00001" in log, "no start line naming FAKE00001", r)
    check(re.search(r"memprobe start p1: free \d+, largest \d+", log), "no memprobe line for P1", r)
    check(re.search(r"memprobe start p9: none \(0x800200d2\)", log), "P9 should not exist under PPSSPP", r)
    check("ledger: kernel" in log, "no ledger line", r)
    f = boot_fields(rec)
    check(rec.startswith("vjoboot1 ") and f.get("mode") == "0" and f.get("stage") == "4" and f.get("seq") == "1",
          "boot.txt should say seq=1 mode=0 stage=4", r)
    check("memprobe ok p1" in log, "the self-test build should log the probe again at ok", r)
    return r


def test_safe_after_incomplete(args):
    """A start after an incomplete one (stage 1, normal) is safe: nothing installed, the record says why."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=7 mode=0 stage=1 inert=0 fault=0 failures=0 api=1 prev=0/4/0/0\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("safe start" in log, "no safe-start line", r)
    check("memprobe" not in log and "ledger:" not in log, "a safe start must not probe or allocate", r)
    check(f.get("seq") == "8" and f.get("mode") == "1" and f.get("failures") == "1" and f.get("inert") == "1",
          "boot.txt should say seq=8 mode=1 failures=1 inert=1", r)
    return r


def test_normal_after_safe(args):
    """After one complete safe start the next is normal again (failures < 2)."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=8 mode=1 stage=1 inert=1 fault=0 failures=1 api=1 prev=0/1/0/0\n"})
    f = boot_fields(r.text("boot.txt"))
    check(f.get("mode") == "0" and f.get("stage") == "4" and f.get("failures") == "1",
          "boot.txt should say mode=0 stage=4 failures=1", r)
    return r


def test_sticky_safe(args):
    """Two failures in a row keep every start safe until the record is reset."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=9 mode=1 stage=1 inert=1 fault=0 failures=2 api=1 prev=0/1/0/0\n"})
    f = boot_fields(r.text("boot.txt"))
    check(f.get("mode") == "1" and f.get("failures") == "2", "boot.txt should stay mode=1 failures=2", r)
    return r


TESTS = [test_normal_start, test_safe_after_incomplete, test_normal_after_safe, test_sticky_safe]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ppsspp", required=True, type=Path)
    ap.add_argument("--prx", required=True, type=Path)
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("-k", default="")
    ap.add_argument("--keep", type=Path, help="copy each test's plugin folder here")
    args = ap.parse_args()
    failed = 0
    for t in TESTS:
        if args.k and args.k not in t.__name__:
            continue
        try:
            r = t(args)
            print(f"PASS {t.__name__}")
            if args.keep:
                shutil.copytree(r.dir, args.keep / t.__name__, dirs_exist_ok=True)
            shutil.rmtree(r.home, ignore_errors=True)
        except Exception as e:  # noqa: BLE001 - report every failure, then fail the run
            failed += 1
            print(f"FAIL {t.__name__}: {e}")
    print(f"ppsspp: {len(TESTS) - failed if not args.k else '?'} passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
