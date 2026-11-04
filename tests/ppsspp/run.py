#!/usr/bin/env python3
"""PPSSPP-headless tests of the resident module against fakevn (docs/design.md §14).

Each test makes a fresh HOME with PSP/PLUGINS/rubi/ (the PRX, plugin.ini, config.ini and any seeded files),
boots fakevn's disc folder in PPSSPPHeadless, and checks the files the plugin wrote (log.txt, boot.txt).
PPSSPP figures are emulator figures: these tests check behaviour, never hardware memory or timing.

  python3 tests/ppsspp/run.py --ppsspp PATH --prx build/psp/selftest/rubi.prx --disc fakevn/disc [--build selftest]
      [-k NAME] [--keep DIR]

--build release runs the tests that do not need the self-test build's extra lines. PPSSPP keeps a plugin loaded even
when its module_start returns 1, so the tests read module_start's return code from PPSSPP's log instead.
"""
import argparse
import re
import struct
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

    def start_rc(self):
        """module_start's return code, from PPSSPP's log: the thread return just before rubi's start thread ends."""
        m = re.search(r"__KernelReturnFromThread: (-?\d+)\n[^\n]*Context switch: rubi -> [^\n]*returned from module",
                      self.out)
        return int(m.group(1)) if m else None


def sfo(entries: dict) -> bytes:
    """A PARAM.SFO with string entries only (the format PPSSPP and the firmware read)."""
    keys = b"".join(k.encode() + b"\0" for k in entries)
    vals, index, koff, voff = b"", b"", 0, 0
    for k, v in entries.items():
        raw = v.encode() + b"\0"
        size = (len(raw) + 3) & ~3
        index += struct.pack("<HHIII", koff, 0x0204, len(raw), size, voff)
        vals += raw.ljust(size, b"\0")
        koff += len(k) + 1
        voff += size
    key_start = 20 + len(index)
    val_start = (key_start + len(keys) + 3) & ~3
    head = b"\0PSF" + struct.pack("<IIII", 0x0101, key_start, val_start, len(entries))
    return (head + index + keys).ljust(val_start, b"\0") + vals


def boot(args, seed: dict, timeout_s: int = 30, homebrew: bool = False, param_sfo: bytes = None) -> Run:
    home = Path(tempfile.mkdtemp(prefix="rubi-ppsspp-"))
    d = home / ".ppsspp" / "PSP" / "PLUGINS" / "rubi"
    d.mkdir(parents=True)
    shutil.copy(args.prx, d / "rubi.prx")
    (d / "plugin.ini").write_text(PLUGIN_INI)
    (d / "config.ini").write_text("enabled = on\n")
    for name, content in seed.items():
        (d / name).write_text(content)
    target = str(Path(args.disc).resolve())
    if param_sfo is not None:  # a copy of the disc folder with another PARAM.SFO
        disc = home / "disc"
        shutil.copytree(Path(args.disc).resolve(), disc)
        (disc / "PSP_GAME" / "PARAM.SFO").write_bytes(param_sfo)
        target = str(disc)
    if homebrew:  # the same program as a homebrew EBOOT.PBP on the Memory Stick: no disc0:
        g = home / ".ppsspp" / "PSP" / "GAME" / "FAKEVN"
        g.mkdir(parents=True)
        shutil.copy(Path(args.disc).resolve().parent / "EBOOT.PBP", g / "EBOOT.PBP")
        target = str(g / "EBOOT.PBP")
    cmd = [str(args.ppsspp), f"--timeout={timeout_s}", "-l", target]
    p = subprocess.run(cmd, env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout_s + 60)
    return Run(home, p.returncode, p.stdout.decode("utf-8", "replace"))


def boot_fields(line: str) -> dict:
    return dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)


def check(cond, msg, run: Run):
    if not cond:
        raise AssertionError(f"{msg}\n--- log.txt\n{run.text('log.txt')}\n--- boot.txt\n{run.text('boot.txt')}")


SELFTEST_ONLY = set()


def selftest_only(f):
    SELFTEST_ONLY.add(f.__name__)
    return f


def test_normal_start(args):
    """A first start: normal mode, the game and the platform identified, the distinct partitions probed, stage ok."""
    r = boot(args, {})
    check(r.start_rc() == 0, f"module_start should return 0 (stay resident), got {r.start_rc()}", r)
    log, rec = r.text("log.txt"), r.text("boot.txt")
    check("Rubi for PSP" in log and "game FAKE00001, platform PPSSPP" in log, "no start line naming FAKE00001 on PPSSPP", r)
    probed = re.findall(r"memprobe start p(\d+):", log)
    check(probed == ["1", "2", "4", "5", "8", "9", "11"], f"the distinct partitions only, in order: {probed}", r)
    check(re.search(r"memprobe start p1: free \d+, largest \d+", log), "no memprobe line for P1", r)
    check(re.search(r"memprobe start p9: none \(0x800200d2\)", log), "P9 should not exist under PPSSPP", r)
    check("ledger: kernel" in log and "stack 8192" in log, "no ledger line with RubiMain's 8 KiB", r)
    f = boot_fields(rec)
    check(rec.startswith("vjoboot1 ") and f.get("mode") == "0" and f.get("stage") == "4" and f.get("seq") == "1",
          "boot.txt should say seq=1 mode=0 stage=4", r)
    check(len((r.dir / "boot.txt").read_bytes()) == 160 and rec.endswith("\n"), "boot.txt must be 160 B", r)
    if args.build == "selftest":
        check("memprobe 10s p1" in log, "the self-test build should log the probe again after 10 s", r)
        check(re.search(r"RubiMain stack free: (\d+ of 8192 B|not available here \(0x[0-9a-f]{8}\))", log),
              "the self-test build logs RubiMain's free stack", r)
    else:
        check("memprobe 10s" not in log, "the release build must not log during play", r)
    return r


def test_safe_after_incomplete(args):
    """A start after an incomplete one (stage 1, normal) is safe: nothing installed, the record says why."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=7 mode=0 stage=1 inert=0 fault=0 failures=0 api=1 prev=0/4/0/0\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("safe start" in log, "no safe-start line", r)
    check("memprobe" not in log and "ledger:" not in log, "a safe start must not probe or allocate", r)
    check(f.get("seq") == "8" and f.get("mode") == "1" and f.get("failures") == "1" and f.get("inert") == "1"
          and f.get("stage") == "1", "boot.txt should say seq=8 mode=1 stage=1 failures=1 inert=1", r)
    check(r.start_rc() == 1, f"a safe start's module_start must return 1 (unload), got {r.start_rc()}", r)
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
    check(f.get("mode") == "1" and f.get("failures") == "2" and f.get("stage") == "1", "boot.txt: mode=1 stage=1 failures=2", r)
    check("until boot.txt is reset" in r.text("log.txt"), "a sticky safe start must say how to reset it", r)
    check(r.start_rc() == 1, f"module_start must return 1, got {r.start_rc()}", r)
    return r


def test_homebrew_inert(args):
    """No disc ID (a homebrew EBOOT.PBP on the Memory Stick): inert, the record complete, nothing probed."""
    r = boot(args, {}, homebrew=True)
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("game none" in log and "no disc ID" in log, "no 'no disc ID' line", r)
    check("memprobe" not in log and "ledger:" not in log, "an inert start must not probe or allocate", r)
    check(f.get("inert") == "1" and f.get("mode") == "0", "boot.txt should say mode=0 inert=1", r)
    check(r.start_rc() == 1, f"module_start must return 1, got {r.start_rc()}", r)
    return r


def test_disc_id_fallback(args):
    """A PARAM.SFO without DISC_ID: the ID comes from UMD_DATA.BIN."""
    r = boot(args, {}, param_sfo=sfo({"CATEGORY": "UG", "TITLE": "fakevn"}))
    check("game FAKE00001" in r.text("log.txt"), "the ID should come from UMD_DATA.BIN", r)
    return r


def test_disc_id_from_sfo(args):
    """PARAM.SFO's DISC_ID comes first (design §5.1)."""
    r = boot(args, {}, param_sfo=sfo({"CATEGORY": "UG", "DISC_ID": "ULJM05467", "TITLE": "fakevn"}))
    check("game ULJM05467" in r.text("log.txt"), "the ID should come from PARAM.SFO", r)
    return r


@selftest_only
def test_reset_with_l_r(args):
    """L + R held at start (self-test start_buttons) resets a sticky record: a normal start with a fresh record."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=9 mode=1 stage=1 inert=1 fault=0 failures=2 api=1 prev=0/1/0/0\n",
                    "selftest.ini": "start_buttons = l+r\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("boot.txt was reset" in log and "memprobe start p1" in log, "the reset start should be a normal one", r)
    check(f.get("seq") == "1" and f.get("mode") == "0" and f.get("failures") == "0" and f.get("stage") == "4",
          "boot.txt should be fresh: seq=1 mode=0 failures=0 stage=4", r)
    check(r.start_rc() == 0, f"module_start must return 0, got {r.start_rc()}", r)
    return r


@selftest_only
def test_hold_l(args):
    """L held at start: Rubi stays off, the record complete."""
    r = boot(args, {"selftest.ini": "start_buttons = l\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("L held at start" in log and "memprobe" not in log, "hold L must skip Rubi without probing", r)
    check(f.get("inert") == "1" and f.get("mode") == "0", "boot.txt should say mode=0 inert=1", r)
    check(r.start_rc() == 1, f"module_start must return 1, got {r.start_rc()}", r)
    return r


def test_record_in_place(args):
    """boot.txt is overwritten in place: a longer old file keeps its size, and the record is read back."""
    old = "vjoboot1 seq=3 mode=0 stage=4 inert=0 fault=0 failures=0 api=1 prev=0/4/0/0\n" + "#" * 300 + "\n"
    r = boot(args, {"boot.txt": old})
    raw = (r.dir / "boot.txt").read_bytes()
    f = boot_fields(raw[:160].decode())
    check(len(raw) == len(old.encode()) and raw[159:160] == b"\n", "boot.txt must keep its size (in place)", r)
    check(f.get("seq") == "4" and f.get("stage") == "4", "boot.txt should say seq=4 stage=4", r)
    return r


def test_log_rotation(args):
    """A log.txt over 64 KiB becomes log.old.txt at start; the new log.txt has this start's lines."""
    r = boot(args, {"log.txt": "old line\n" * 8000})
    check((r.dir / "log.old.txt").exists() and r.text("log.old.txt").startswith("old line"), "no log.old.txt", r)
    check(r.text("log.txt").lstrip().startswith("[") and "old line" not in r.text("log.txt"), "log.txt not rotated", r)
    return r


TESTS = [test_normal_start, test_safe_after_incomplete, test_normal_after_safe, test_sticky_safe, test_homebrew_inert,
         test_disc_id_fallback, test_disc_id_from_sfo, test_reset_with_l_r, test_hold_l, test_record_in_place,
         test_log_rotation]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ppsspp", required=True, type=Path)
    ap.add_argument("--prx", required=True, type=Path)
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("--build", choices=["selftest", "release"], default="selftest")
    ap.add_argument("-k", default="")
    ap.add_argument("--keep", type=Path, help="copy each test's plugin folder here")
    args = ap.parse_args()
    failed = ran = 0
    for t in TESTS:
        if args.k and args.k not in t.__name__:
            continue
        if args.build != "selftest" and t.__name__ in SELFTEST_ONLY:
            continue
        ran += 1
        try:
            r = t(args)
            print(f"PASS {t.__name__}")
            if args.keep:
                shutil.copytree(r.dir, args.keep / t.__name__, dirs_exist_ok=True)
            shutil.rmtree(r.home, ignore_errors=True)
        except Exception as e:  # noqa: BLE001 - report every failure, then fail the run
            failed += 1
            print(f"FAIL {t.__name__}: {e}")
    print(f"ppsspp {args.build}: {ran - failed} passed, {failed} failed")
    sys.exit(1 if failed or ran == 0 else 0)


if __name__ == "__main__":
    main()
