#!/usr/bin/env python3
"""PPSSPP-headless tests of the resident module against fakevn (docs/design.md §14).

Each test makes a fresh HOME with PSP/PLUGINS/rubi/ (the PRX, rubi_ui.prx, plugin.ini, config.ini and any seeded
files), boots fakevn's disc folder in PPSSPPHeadless, and checks the files the plugin wrote (log.txt, boot.txt, the
self-test build's frame dumps) and the one fakevn wrote (ms0:/fakevn.txt: its pages' vblank counts and the buttons it
read). PPSSPP figures are emulator figures: these tests check behaviour, never hardware memory or timing.

  python3 tests/ppsspp/run.py --ppsspp PATH --prx build/psp/selftest/rubi.prx --ui build/psp/ui/selftest/rubi_ui.prx
      --disc fakevn/disc [--build selftest] [--probe-prx build/psp/probe/rubi_probe.prx] [-k NAME] [--keep DIR]
  python3 tests/ppsspp/run.py --ppsspp PATH --zip build/package/Rubi-PSP-0.0.1-debug-standin.zip --disc fakevn/disc

--build release and --build debug run the tests that do not need the self-test build's extra lines, and --build debug
the debug build's probe tests too (with --probe-prx, the test module beside it). --zip installs a release zip as a user
would (extracted into the memory stick's root: SEPLUGINS/rubi/ and PSP/PLUGINS/rubi/plugin.ini), boots fakevn and checks
its log (in the -debug zip, the probe's lines every 10 s). PPSSPP keeps a plugin loaded even when its module_start
returns 1, so the tests read module_start's return code from PPSSPP's log instead.
"""
import argparse
import json
import re
import struct
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

PLUGIN_INI = """[options]
version = 1
type = prx
filename = rubi.prx
name = Rubi for PSP

[games]
ALL = true
"""


# A stand-in for the dictionary the debug build's read test times: 1,310,728 B, not a dictionary (no VJDICT magic).
STANDIN_DICT = b"RUBISTND" + bytes(range(256)) * 5120


class Run:
    def __init__(self, home: Path, rc: int, out: str, data: str = "PSP/PLUGINS/rubi"):
        self.home, self.rc, self.out = home, rc, out
        self.dir = home / ".ppsspp" / data

    def text(self, name: str) -> str:
        p = self.dir / name
        return p.read_text("utf-8", "replace") if p.exists() else ""

    def fakevn(self) -> str:
        p = self.home / ".ppsspp" / "fakevn.txt"
        return p.read_text("utf-8", "replace") if p.exists() else ""

    def at(self, needle: str) -> float:
        """The log time of the first line containing needle, or -1."""
        for line in self.text("log.txt").splitlines():
            if needle in line:
                m = re.match(r"\[(\d+)\.(\d+)\]", line)
                return int(m.group(1)) + int(m.group(2)) / 1000 if m else -1
        return -1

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


def run_ppsspp(args, home: Path, target: str, timeout_s: int):
    cmd = [str(args.ppsspp), f"--timeout={timeout_s}", "-l", target]
    p = subprocess.run(cmd, env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout_s + 60)
    return p.returncode, p.stdout.decode("utf-8", "replace")


def boot(args, seed: dict, timeout_s: int = 30, homebrew: bool = False, param_sfo: bytes = None,
         seconds: int = 0, setup=None) -> Run:
    """seed: files for the plugin's folder (text or bytes, names may hold a subdirectory); seconds: fakevn's run time
    (ms0:/fakevn.ini), 0 for its default (each page once, about 16 s); setup: setup(home, the plugin's folder) adds
    more files or plugins (tests/ppsspp/dict.py)."""
    home = Path(tempfile.mkdtemp(prefix="rubi-ppsspp-"))
    d = home / ".ppsspp" / "PSP" / "PLUGINS" / "rubi"
    d.mkdir(parents=True)
    shutil.copy(args.prx, d / "rubi.prx")
    if getattr(args, "probe_prx", None):
        shutil.copy(args.probe_prx, d / "rubi_probe.prx")
    if getattr(args, "ui", None) and not seed.pop("__no_ui__", None):
        shutil.copy(args.ui, d / "rubi_ui.prx")
    seed.pop("__no_ui__", None)
    (d / "plugin.ini").write_text(PLUGIN_INI)
    (d / "config.ini").write_text("enabled = on\n")
    for name, content in seed.items():
        (d / name).parent.mkdir(parents=True, exist_ok=True)
        if content is None:
            (d / name).unlink(missing_ok=True)
        elif isinstance(content, bytes):
            (d / name).write_bytes(content)
        else:
            (d / name).write_text(content)
    if seconds:
        (home / ".ppsspp" / "fakevn.ini").write_text(f"seconds = {seconds}\n")
    if setup:  # more files or plugins (tests/ppsspp/dict.py)
        setup(home, d)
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
    rc, out = run_ppsspp(args, home, target, timeout_s)
    return Run(home, rc, out)


def boot_fields(line: str) -> dict:
    return dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)


def check(cond, msg, run: Run):
    if not cond:
        raise AssertionError(f"{msg}\n--- log.txt\n{run.text('log.txt')}\n--- boot.txt\n{run.text('boot.txt')}")


SELFTEST_ONLY = set()
DEBUG_ONLY = set()


def selftest_only(f):
    SELFTEST_ONLY.add(f.__name__)
    return f


OVERLAY_ONLY = set()  # the overlay's tests: not for the debug build, which has none (docs/display.md)


def with_overlay(f):
    OVERLAY_ONLY.add(f.__name__)
    return f


def debug_only(f):
    DEBUG_ONLY.add(f.__name__)
    return f


P1 = (0x08000000, 0x08400000)  # PPSSPP's kernel memory, physical: the probe's bench partition there [measured: design §2]


def in_p1(hexaddr: str) -> bool:
    return P1[0] <= (int(hexaddr, 16) & 0x1FFFFFFF) < P1[1]


def no_probe(r: Run):
    """The release build's log has no probe line, and it writes no probe.txt."""
    log = r.text("log.txt")
    check(not re.search(r"\] (probe|debug build)", log) and "memprobe 10s" not in log,
          "the release build must not run the probe or log during play", r)
    check(not (r.dir / "probe.txt").exists(), "the release build must not write probe.txt", r)


def check_probe(r: Run, data: str, dict_size: int, seconds: int):
    """The debug build's probe under PPSSPP, where P1 is the bench partition: its record, the frame test (both
    patterns set and the game's framebuffer put back), the read test, the nub, a partition line every 10 s, the test
    module loaded, started, stopped and unloaded, a thread with its stack there, and the extra pool back to 0."""
    log = r.text("log.txt")
    check("debug build: memory probe at start and every 10 s; during play it writes probe.txt" in log,
          "no debug header line", r)
    check("probe: run 1, steps skipped 0x000" in log, "the first run skips no step", r)
    check("probe frame vram (bars side by side): set 0x00000000; the display has 0x04000000 stride 512 format 0" in log,
          "the VRAM pattern set and shown", r)
    m = re.search(r"probe frame p1 \(bars stacked\): set 0x00000000; the display has 0x(\w+) stride 512 format 0", log)
    check(m and in_p1(m.group(1)), "the second pattern from a block in P1 (the bench)", r)
    check("probe frame: the game's framebuffer put back (0x00000000)" in log, "the game's framebuffer put back", r)
    if dict_size:
        off = 1048576 if dict_size >= 2 * 1048576 else 0
        seq = min(1048576, dict_size - off)
        check(f"probe read: {data}dict/plaintext.vjdict, {dict_size} B, buffer in p1: {seq} B from {off} in "
              f"{(seq + 65535) // 65536} reads of 65536 B: " in log, "the sequential read's line", r)
        check(re.search(r"probe read: 64 random reads of 4096 B: min \d+, mean \d+, p50 \d+, p90 \d+, max \d+ us "
                        r"\(0 short\)", log), "the random reads' line", r)
    m = re.search(r"probe nub at rest: (\d+) samples in (\d+) ms", log)
    check(m and int(m.group(1)) >= 100 and 2900 <= int(m.group(2)) <= 3500, "the nub sampled for 3 s", r)
    whens = re.findall(r"memprobe (\d+)s: p1 \d+/\d+ p2 \d+/\d+ p4 \d+/\d+ p5 \d+/\d+ p8 \d+/\d+ p9 - p11 -", log)
    want = [str(s) for s in range(10, min(seconds, 31), 10)]
    check(whens[:len(want)] == want, f"a partition line every 10 s, flushed every 30 s: {whens}, want {want}", r)
    m = re.search(r"probe load p1: loaded 0x([0-7]\w{7}): text 0x(\w+), \d+ B text, \d+ B data, 319492 B bss", log)
    check(m and in_p1(m.group(2)), "the test module loaded, into P1 (PPSSPP ignores mpidtext)", r)
    check(re.search(r"probe load p1: started 0x[0-7]\w{7} \(module_start 0\)", log), "the test module started", r)
    m = re.search(r"probe load p1: bss 0x(\w+)-0x(\w+); start thread's stack 0x(\w+)", log)
    check(m and in_p1(m.group(1)) and int(m.group(2), 16) - int(m.group(1), 16) == 319488,
          "the test module wrote where its 312 KiB of bss and its start thread are", r)
    check(re.search(r"probe load p1: stopped 0x00000000 \(module_stop 0\); stop thread's stack 0x\w+", log),
          "the test module stopped", r)
    check(re.search(r"probe load p1: unloaded 0x[0-7]\w{7}", log), "the test module unloaded", r)
    free = {w: int(v) for w, v in re.findall(r"probe load p1, (before|loaded|unloaded): p1 free (\d+)", log)}
    check(set(free) == {"before", "loaded", "unloaded"} and free["before"] - free["loaded"] >= 319488 and
          free["unloaded"] == free["before"], f"P1's free size around the load: {free}", r)
    m = re.search(r"probe thread p1: created 0x[0-7]\w{7}, started 0x00000000, ended 0x00000000; its stack 0x(\w+)", log)
    check(m and in_p1(m.group(1)), "the thread ran, its stack in P1", r)
    check(re.search(r"probe stack: RubiMain: ", log), "RubiMain's stack line", r)
    check("probe ledger: extra pool 0 B now" in log, "the extra pool reads 0 after the probe", r)
    rec = (r.dir / "probe.txt").read_bytes() if (r.dir / "probe.txt").exists() else b""
    check(len(rec) == 64 and rec.startswith(b"rubiprobe1 run=1 step=0 skip=0x0 ") and rec.endswith(b"\n"),
          f"probe.txt: one 64 B record with no step running: {rec!r}", r)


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
    check(len((r.dir / "boot.txt").read_bytes()) == 224 and rec.endswith("\n"),
          "boot.txt must be 224 B: the 160 B record and the 64 B session line", r)
    if args.build == "selftest":
        check("memprobe 10s p1" in log, "the self-test build should log the probe again after 10 s", r)
        check(re.search(r"RubiMain stack free: (\d+ of 8192 B|not available here \(0x[0-9a-f]{8}\))", log),
              "the self-test build logs RubiMain's free stack", r)
    elif args.build == "debug":
        check(re.search(r"memprobe 10s: p1 \d+/\d+", log), "the debug build logs the partitions at 10 s", r)
    else:
        no_probe(r)
    return r


def test_safe_after_incomplete(args):
    """A start after an incomplete one (stage 1, normal) is safe: nothing installed, the record says why."""
    r = boot(args, {"boot.txt": "vjoboot1 seq=7 mode=0 stage=1 inert=0 fault=0 failures=0 api=1 prev=0/4/0/0\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("safe start" in log, "no safe-start line", r)
    check("memprobe" not in log and "ledger:" not in log, "a safe start must not probe or allocate", r)
    check(not (r.dir / "probe.txt").exists(), "a safe start must not run the debug build's probe", r)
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
    check(not (r.dir / "probe.txt").exists(), "an inert start must not run the debug build's probe", r)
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


@debug_only
def test_debug_probe(args):
    """The debug build's probe with the test module and a stand-in dictionary, in a 40 s game: every line it logs."""
    r = boot(args, {"dict/plaintext.vjdict": STANDIN_DICT}, seconds=40)
    check(r.start_rc() == 0, f"module_start should return 0, got {r.start_rc()}", r)
    check_probe(r, "ms0:/PSP/PLUGINS/rubi/", len(STANDIN_DICT), 40)
    return r


@debug_only
def test_debug_skips_unfinished_step(args):
    """A step the last run left unfinished (probe.txt) is skipped from then on; the others still run."""
    r = boot(args, {"probe.txt": b"rubiprobe1 run=4 step=4 skip=0x0".ljust(63) + b"\n"})  # step 4: load p1
    log = r.text("log.txt")
    check("probe: the last run did not finish step load p1: it is skipped from now on" in log,
          "the unfinished step is named", r)
    check("probe load p1: skipped: it did not finish in an earlier run" in log and "probe load p1: loaded" not in log,
          "the unfinished step is skipped", r)
    check("probe thread p1: created" in log and "probe frame p1" in log and "probe nub at rest" in log,
          "the other steps still run", r)
    rec = (r.dir / "probe.txt").read_bytes()
    check(len(rec) == 64 and rec.startswith(b"rubiprobe1 run=5 step=0 skip=0x10 "), f"probe.txt: {rec!r}", r)
    return r


@debug_only
def test_debug_without_dict_or_module(args):
    """Without the dictionary or the test module the probe says so, still runs its other steps and gives back all."""
    r = boot(args, {"rubi_probe.prx": None})
    log = r.text("log.txt")
    check("probe read: ms0:/PSP/PLUGINS/rubi/dict/plaintext.vjdict: cannot open it" in log, "no dictionary: said", r)
    check("probe load p1: ms0:/PSP/PLUGINS/rubi/rubi_probe.prx is missing" in log, "no test module: said", r)
    check("probe thread p1: created" in log and "probe ledger: extra pool 0 B now" in log, "the rest runs", r)
    check(boot_fields(r.text("boot.txt")).get("stage") == "4", "the start completes", r)
    return r


def safe_extract(z: zipfile.ZipFile, dest: Path):
    for name in z.namelist():
        if name.startswith("/") or ".." in Path(name).parts:
            raise AssertionError(f"unsafe path in the zip: {name}")
    z.extractall(dest)


def test_zip_install(args):
    """The release zip as a user installs it: extracted into the memory stick's root, so PSP/PLUGINS/rubi/plugin.ini
    points PPSSPP at SEPLUGINS/rubi/rubi.prx and the data directory is SEPLUGINS/rubi/. fakevn boots, the plugin
    writes its log there; the -debug zip runs the probe (its lines every 10 s) on the zip's own dictionary."""
    home = Path(tempfile.mkdtemp(prefix="rubi-zip-"))
    ms = home / ".ppsspp"
    ms.mkdir()
    with zipfile.ZipFile(args.zip) as z:
        safe_extract(z, ms)
        manifest = json.loads(z.read("MANIFEST.json"))
    debug = manifest["variant"] == "debug"
    seconds = 40 if debug else 0
    if seconds:
        (ms / "fakevn.ini").write_text(f"seconds = {seconds}\n")
    rc, out = run_ppsspp(args, home, str(Path(args.disc).resolve()), 60)
    r = Run(home, rc, out, data="SEPLUGINS/rubi")
    log = r.text("log.txt")
    check(f"Rubi for PSP {manifest['version']} ({'debug' if debug else 'release'}) started: game FAKE00001, platform "
          f"PPSSPP, data ms0:/SEPLUGINS/rubi/" in log, "the zip's plugin starts with SEPLUGINS/rubi/ as its data", r)
    check(r.start_rc() == 0, f"module_start should return 0, got {r.start_rc()}", r)
    check(boot_fields(r.text("boot.txt")).get("stage") == "4", "boot.txt should say stage=4", r)
    check(not (ms / "PSP" / "PLUGINS" / "rubi" / "log.txt").exists(), "nothing is written beside plugin.ini", r)
    if debug:
        check_probe(r, "ms0:/SEPLUGINS/rubi/", (r.dir / "dict" / "plaintext.vjdict").stat().st_size, seconds)
    else:
        no_probe(r)
    return r


def test_log_rotation(args):
    """A log.txt over 64 KiB becomes log.old.txt at start; the new log.txt has this start's lines."""
    r = boot(args, {"log.txt": "old line\n" * 8000})
    check((r.dir / "log.old.txt").exists() and r.text("log.old.txt").startswith("old line"), "no log.old.txt", r)
    check(r.text("log.txt").lstrip().startswith("[") and "old line" not in r.text("log.txt"), "log.txt not rotated", r)
    return r


# ---- the display part: the hooks, the freeze, the overlay module, the watchdog (design §6, §7)

def boot_fields_session(text: str) -> dict:
    for line in text.splitlines():
        if line.startswith("rubisess1 "):
            return boot_fields(line)
    return {}


def fakevn_pages(run: Run) -> list:
    """[(page, frames, vcount at its start, at its end)] from fakevn.txt."""
    return [tuple(int(x) for x in m)
            for m in re.findall(r"^page (\d+) frames (\d+) vcount (\d+) (\d+)(?: ticks \d+ \d+)?$", run.fakevn(), re.M)]


def fakevn_ticks(run: Run) -> list:
    """[(ticks at a page's start, at its end)]: fakevn's second display thread's vblank count."""
    return [(int(a), int(b)) for a, b in re.findall(r"^page \d+ frames \d+ vcount \d+ \d+ ticks (\d+) (\d+)$", run.fakevn(), re.M)]


def fakevn_long_calls(run: Run) -> list:
    """[(call, vblanks)]: fakevn's main-thread display calls that took more than 30 vblanks (only a freeze does)."""
    return [(c, int(n)) for c, n in re.findall(r"^long (\w+) (\d+) vcount \d+$", run.fakevn(), re.M)]


def fakevn_threads(run: Run) -> tuple:
    m = re.search(r"^thread main (0x[0-9a-f]+) ticker (0x[0-9a-f]+)$", run.fakevn(), re.M)
    return (int(m.group(1), 16), int(m.group(2), 16)) if m else (-1, -1)


def line_of(run: Run, needle: str) -> int:
    """The index of the first log line containing needle, or -1."""
    for i, line in enumerate(run.text("log.txt").splitlines()):
        if needle in line:
            return i
    return -1


def in_order(run: Run, *needles) -> bool:
    at = [line_of(run, n) for n in needles]
    return all(i >= 0 for i in at) and at == sorted(at)


def fakevn_buttons(run: Run) -> list:
    """[(buttons, vcount)]: each change of the buttons fakevn read."""
    return [(int(b, 16), int(v)) for b, v in re.findall(r"^buttons (0x[0-9a-f]+) vcount (\d+)$", run.fakevn(), re.M)]


def frame0(run: Run) -> int:
    m = re.search(r"frame 0 is vcount (\d+)", run.text("log.txt"))
    return int(m.group(1)) if m else -1


def raw(run: Run, name: str):
    """(width, height, format, pixels as ints) of a self-test frame dump."""
    b = (run.dir / name).read_bytes()
    w, h = struct.unpack_from("<HH", b, 8)
    fmt, bpp = b[12], b[13]
    px = struct.unpack_from("<%d%s" % (w * h, "I" if bpp == 4 else "H"), b, 16)
    return w, h, fmt, px


OPEN_CLOSE = "frame=300 buttons=L\nframe=303 buttons=L|R\nframe=310 buttons=\nframe=400 buttons=L|R\nframe=406 buttons=\n"


@selftest_only
def test_overlay_open_close(args):
    """L + R at frame 300 opens the overlay over a frozen fakevn, L + R at 400 closes it: the UI module loads into P1
    before the freeze and unloads after the release, the extra pool reads 0, the test pattern is drawn over the dimmed
    frame on the buffer the display shows, the frame is restored exactly, fakevn's page did not advance while frozen,
    and the first close writes ok and open=0."""
    r = boot(args, {"selftest.ini": OPEN_CLOSE})
    log = r.text("log.txt")
    check("rubi_ui.prx loaded into p1" in log and "full tier" in log, "the UI module should load into P1 (PPSSPP)", r)
    check(re.search(r"frozen: in sceDisplay\w+", log), "no freeze line", r)
    t_load, t_frame, t_close, t_unload = (r.at("rubi_ui.prx loaded"), r.at("ui: frame 0x"), r.at("close: boot.txt"),
                                          r.at("unloaded (0x"))
    check(0 < t_load <= t_frame <= t_close <= t_unload, f"order: load {t_load} freeze {t_frame} close {t_close} "
          f"unload {t_unload}", r)
    check("ui: extra pool 0 B in buffers" in log, "the UI's buffers must be 0 after the close", r)
    m = re.search(r"extra pool after the close: (\d+) B, (\d+) blocks; p1 free (\d+) B before, (\d+) B after", log)
    check(m and m.group(1) == "0" and m.group(2) == "0" and m.group(3) == m.group(4),
          "the extra pool must read 0 and P1's free size must come back", r)
    # the pattern: drawn on the buffer the display shows after a vblank (NEXTFRAME latched), over the dimmed frame
    drawn = re.search(r"ui: frame (0x[0-9a-f]+) stride", log)
    shown = re.search(r"ui: shown after a vblank: (0x[0-9a-f]+)", log)
    check(drawn and shown and drawn.group(1) == shown.group(1), "the overlay must be on the shown buffer", r)
    w, h, fmt, op = raw(r, "selftest_open.raw")
    _, _, _, bk = raw(r, "selftest_backup.raw")
    _, _, _, cl = raw(r, "selftest_closed.raw")
    check((w, h, fmt) == (480, 272, 3), f"dump {w}x{h} format {fmt}", r)
    dim = lambda c: ((c >> 1) & 0x007F7F7F) | (c & 0xFF000000)  # noqa: E731
    outside = [(x, y) for y in range(h) for x in range(w) if not (24 <= x < 456 and 64 <= y < 208)]
    bad = sum(1 for x, y in outside if op[y * w + x] != dim(bk[y * w + x]))
    check(bad == 0, f"{bad} pixels outside the box are not the frame dimmed", r)
    check(all(op[64 * w + x] == 0xFFFFFFFF for x in range(24, 456)) and all(op[y * w + 24] == 0xFFFFFFFF for y in range(64, 208)),
          "the box's border must be white", r)
    check(bk[0] in (0xFF206040,) and op[0] == dim(bk[0]), f"the backup should hold page 1's colour, got 0x{bk[0]:08x}", r)
    check(sum(1 for y in range(80, 96) for x in range(40, 456) if op[y * w + x] == 0xFFFFFFFF) > 100,
          "the disc ID's text must be drawn", r)
    check(cl == bk, "the frame must be the game's again after the close", r)
    # the game was frozen: one page took the open's length longer, its frame count unchanged
    pages = fakevn_pages(r)
    check(len(pages) == 4 and all(p[1] == 240 for p in pages), f"fakevn's pages: {pages}", r)
    spans = [p[3] - p[2] for p in pages]
    check(spans[1] >= 240 + 80 and all(240 <= s <= 245 for i, s in enumerate(spans) if i != 1),
          f"page 1 should hold while frozen (frames 303-400), spans {spans}", r)
    check(fakevn_buttons(r) == [], f"no button of the chord or the overlay may reach the game: {fakevn_buttons(r)}", r)
    # the call that froze the game is the one that held it, and the game's second display thread was held too
    frozen = re.search(r"frozen: in (\w+)(?:\(NEXTFRAME\))?, \d+ ms after the arm \(thread (0x[0-9a-f]+)\)", log)
    main_thread, ticker = fakevn_threads(r)
    check(frozen and int(frozen.group(2), 16) == main_thread, f"fakevn's main thread should freeze ({main_thread:#x})", r)
    want = "setfb" if frozen.group(1) == "sceDisplaySetFrameBuf" else "wait"
    longs = fakevn_long_calls(r)
    check(len(longs) == 1 and longs[0][0] == want and longs[0][1] >= 80,
          f"one long call, the freezing one ({want}), expected: {longs}", r)
    held = re.search(r"released: close; (\d+) calls held", log)
    check(held and int(held.group(1)) >= 1, "the second display thread's call must have been held", r)
    ticks = fakevn_ticks(r)
    check(len(ticks) == 4 and ticks[1][1] - ticks[1][0] <= 240 + 5,
          f"fakevn's second display thread must not run while frozen: ticks {ticks}, pages {pages}", r)
    # the watchdog's raise before the arm; the marks while frozen, before the release (self-test lines)
    check(in_order(r, "priority: RubiMain to 0x2f", "open: armed"), "RubiMain must rise to 0x2f before the arm", r)
    check(in_order(r, "close: boot.txt open=0", "release: the game goes on", "priority: RubiMain to 0x77"),
          "open=0 and ok are written while frozen, then the release, then RubiMain back to 0x77", r)
    f = boot_fields(r.text("boot.txt"))
    s = boot_fields_session(r.text("boot.txt"))
    check(f.get("stage") == "4" and s.get("open") == "0", "boot.txt: stage 4 and open=0 after the close", r)
    check(len((r.dir / "boot.txt").read_bytes()) == 224, "boot.txt: the record and the session line, 224 B", r)
    return r


@selftest_only
def test_lone_l_tap(args):
    """A lone tap of L (3 frames) reaches fakevn once, late: held back while pressed, replayed after its release."""
    r = boot(args, {"selftest.ini": "frame=500 buttons=L\nframe=503 buttons=\n"})
    v0, b = frame0(r), fakevn_buttons(r)
    presses = [v for x, v in b if x & 0x100]
    check(v0 > 0 and len(presses) == 1, f"one L press expected, fakevn read {b}", r)
    check(presses[0] >= v0 + 503, f"the press must arrive after the release (frame 503, vcount {v0 + 503}), at {presses[0]}", r)
    rel = [v for x, v in b if v > presses[0] and not x & 0x100]
    check(rel and rel[0] - presses[0] >= 2, f"the replay must last at least 34 ms (2 frames): {b}", r)
    check(len(re.findall(r"^latch make 0x00000100", r.fakevn(), re.M)) == 1, "the latch must make L once", r)
    check("open:" not in r.text("log.txt"), "a tap is not the chord", r)
    return r


@selftest_only
def test_watchdog_releases_hung_ui(args):
    """A UI that stops after the open (hang_ui = block): the watchdog releases the game about 2 s after the freeze,
    the overlay is off for the session (a later L + R passes straight through), and the exit writes note=wd."""
    script = OPEN_CLOSE.replace("frame=400 buttons=L|R\nframe=406 buttons=\n", "") + \
        "frame=700 buttons=L|R\nframe=712 buttons=\nhang_ui = block\n"
    r = boot(args, {"selftest.ini": script})
    log = r.text("log.txt")
    m = re.search(r"watchdog: released the game (\d+) ms after the freeze \(no heartbeat for 2 s\)", log)
    check(m and 2000 <= int(m.group(1)) <= 2400, f"the watchdog should release after 2 s: {m and m.group(0)}", r)
    check("ui: released by the watchdog" in log and in_order(r, "ui: released by the watchdog", "unloaded (0x"),
          "the hung UI exits, then the unload", r)
    check(in_order(r, "priority: RubiUi to 0x77", "release: the game goes on", "priority: RubiMain to 0x76"),
          "the release's order: RubiUi to 0x77, then the release, then RubiMain to 0x76", r)
    check("close: boot.txt" not in log, "a release is no close: no ok, no open=0 from the UI", r)
    spans = [p[3] - p[2] for p in fakevn_pages(r)]
    check(len(spans) == 4 and 240 + 110 <= spans[1] <= 240 + 160, f"page 1 frozen for about 2 s: {spans}", r)
    v0, b = frame0(r), fakevn_buttons(r)
    check(any(x & 0x300 == 0x300 and v0 + 700 <= v <= v0 + 702 for x, v in b),
          f"after the release L + R must pass straight through, at once: {b}", r)
    s = boot_fields_session(r.text("boot.txt"))
    check(s.get("note") == "wd" and s.get("open") == "0", f"the exit writes note=wd: {s}", r)
    check(boot_fields(r.text("boot.txt")).get("stage") == "4", "the exit still writes ok", r)
    return r


@selftest_only
def test_without_ui_module(args):
    """No rubi_ui.prx: the open fails cleanly, the overlay is off for the session, L and R pass straight through."""
    r = boot(args, {"selftest.ini": OPEN_CLOSE + "frame=600 buttons=L\nframe=640 buttons=\n", "__no_ui__": "1"})
    log = r.text("log.txt")
    check("rubi_ui.prx is missing" in log and "off for the session" in log, "the missing module must be logged", r)
    v0, b = frame0(r), fakevn_buttons(r)
    check(any(x & 0x100 and v0 + 600 <= v <= v0 + 602 for x, v in b), f"L must pass at once now: {b}", r)
    check(boot_fields_session(r.text("boot.txt")).get("note") == "ui", "the note says why at the next open", r)
    return r


@selftest_only
def test_exit_chord_cancels_open(args):
    """ARK-4's exit chord with L + R pressed first (review round 4, ux 35): L + R at frame 300, START 10 frames later,
    then DOWN. The open waits for the chord window before it arms, so it is cancelled before any freeze; from START on
    every button passes straight through (on a PSP, ARK-4's own hooks then see their chord); the UI module is unloaded."""
    script = ("frame=300 buttons=L|R\nframe=310 buttons=L|R|START\nframe=312 buttons=L|R|START|DOWN\n"
              "frame=330 buttons=\n")
    r = boot(args, {"selftest.ini": script})
    log = r.text("log.txt")
    check("frozen:" not in log and "ui: frame 0x" not in log, "the game must not be frozen", r)
    check("released: exit chord" in log or "cancelled before the arm (exit chord)" in log, "the open must end by the exit chord", r)
    check("unloaded (0x" in log and "extra pool after the close: 0 B, 0 blocks" in log, "unloaded, pool 0", r)
    v0, b = frame0(r), fakevn_buttons(r)
    lrsd = 0x100 | 0x200 | 0x8 | 0x40
    check(any(x & lrsd == lrsd and v0 + 312 <= v <= v0 + 314 for x, v in b),
          f"L + R + START + DOWN must reach the game at once: {b}", r)
    check(not any(x & 0x300 and v < v0 + 310 for x, v in b), f"the chord itself must not reach the game: {b}", r)
    spans = [p[3] - p[2] for p in fakevn_pages(r)]
    check(len(spans) == 4 and all(240 <= s <= 245 for s in spans), f"no page held: {spans}", r)
    check("last end: exit chord" in log, "the exit line must say the exit chord ended the open", r)
    return r


def released_open(args, hang: str) -> Run:
    """An open at frame 300 (and L + R at frame 400) with RubiUi stopping at `hang` until the watchdog releases."""
    return boot(args, {"selftest.ini": OPEN_CLOSE + f"hang_ui = {hang}\n"})


@selftest_only
def test_watchdog_stuck_ui(args):
    """A UI that never exits after the release (hang_ui = stuck): the game runs on, the module stays loaded (it is
    never unloaded under a running thread), and the exit writes note=wd."""
    r = released_open(args, "stuck")
    log = r.text("log.txt")
    check(re.search(r"watchdog: released the game \d+ ms after the freeze \(no heartbeat for 2 s\)", log), "no release", r)
    check("unloaded (0x" not in log and "extra pool after the close" not in log,
          "the UI module must not be unloaded while RubiUi runs", r)
    check(len(fakevn_pages(r)) == 4 and boot_fields_session(r.text("boot.txt")).get("note") == "wd",
          "the game must run to its end, and the exit write note=wd", r)
    return r


@selftest_only
def test_watchdog_during_draw(args):
    """The UI stops after the first band of the pattern (hang_ui = draw); after the release it must draw nothing more:
    the game's buffer holds the first band dimmed and the game's own pixels below it."""
    r = released_open(args, "draw")
    log = r.text("log.txt")
    check("watchdog: released the game" in log and "close: boot.txt" not in log, "a release, no close", r)
    w, h, fmt, after = raw(r, "selftest_after.raw")
    _, _, _, bk = raw(r, "selftest_backup.raw")
    dim = lambda c: ((c >> 1) & 0x007F7F7F) | (c & 0xFF000000)  # noqa: E731
    first = sum(1 for y in range(34) for x in range(w) if after[y * w + x] != dim(bk[y * w + x]))
    rest = sum(1 for y in range(34, h) for x in range(w) if after[y * w + x] != bk[y * w + x])
    check(first == 0 and rest == 0, f"after the release: {first} pixels of the first band not dimmed, {rest} below it "
          "not the game's", r)
    return r


@selftest_only
def test_watchdog_at_close(args):
    """The UI stops at the close, before the restore (hang_ui = close): after the release it must not restore the frame
    (the running game owns its buffer) and must write neither open=0 nor ok."""
    r = released_open(args, "close")
    log = r.text("log.txt")
    check("ui: L + R: closing" in log and "watchdog: released the game" in log, "a close, then a release", r)
    check("close: boot.txt" not in log, "a released UI's close must write no marks", r)
    _, _, _, after = raw(r, "selftest_after.raw")
    _, _, _, op = raw(r, "selftest_open.raw")
    check(after == op, "the frame must be left as it was (no restore after the release)", r)
    return r


def test_poweroff_not_sticky(args):
    """design §12's power-off rule: the last session reached stage 2 with the overlay closed and ended without its
    exit (a power-off). With one failure already counted, the start is a safe one, but not a sticky one."""
    rec = "vjoboot1 seq=5 mode=0 stage=2 inert=0 fault=0 failures=1 api=1 prev=1/1/1/0".ljust(159) + "\n"
    r = boot(args, {"boot.txt": rec + "rubisess1 open=0 note=-".ljust(63) + "\n"})
    log, f = r.text("log.txt"), boot_fields(r.text("boot.txt"))
    check("no failure counted" in log and "safe start" in log and "until boot.txt is reset" not in log,
          "a safe start that does not count the power-off", r)
    check(f.get("mode") == "1" and f.get("failures") == "1" and f.get("inert") == "1", f"boot.txt: {f}", r)
    return r


@with_overlay
def test_exit_writes_ok(args):
    """No open: boot.txt says stage 2 while the game runs and ok once fakevn calls sceKernelExitGame (PPSSPP runs no
    reboot phase; a CFW marks it in module_reboot_phase)."""
    r = boot(args, {})
    log = r.text("log.txt")
    check(re.search(r"hooks \(PPSSPP import stubs\): \d+ display, \d+ controller, the exit", log), "no hooks line", r)
    check("exit: boot.txt ok, open=0, note=-; the overlay was closed (last end: none)" in log,
          "the exit hook must write ok and say the overlay was closed", r)
    check(boot_fields(r.text("boot.txt")).get("stage") == "4" and fakevn_pages(r), "stage 4 after the exit", r)
    return r


@with_overlay
def test_open_left_set(args):
    """boot.txt says open=1 (the PSP stopped with the overlay open): the overlay is off this session, text capture is
    not touched, and the next session's first open says why (note=open)."""
    rec = "vjoboot1 seq=3 mode=0 stage=4 inert=0 fault=0 failures=0 api=1 prev=0/4/0/0".ljust(159) + "\n"
    r = boot(args, {"boot.txt": rec + "rubisess1 open=1 note=-".ljust(63) + "\n"})
    log = r.text("log.txt")
    check("overlay: off for this session (boot.txt says open=1" in log, "open=1 must keep the overlay off", r)
    s = boot_fields_session(r.text("boot.txt"))
    check(s.get("open") == "0" and s.get("note") == "open", f"the session line after: {s}", r)
    return r


TESTS = [test_normal_start, test_safe_after_incomplete, test_normal_after_safe, test_sticky_safe, test_homebrew_inert,
         test_disc_id_fallback, test_disc_id_from_sfo, test_reset_with_l_r, test_hold_l, test_record_in_place,
         test_log_rotation, test_debug_probe, test_debug_skips_unfinished_step, test_debug_without_dict_or_module,
         test_overlay_open_close, test_lone_l_tap, test_watchdog_releases_hung_ui, test_without_ui_module,
         test_exit_chord_cancels_open, test_watchdog_stuck_ui, test_watchdog_during_draw, test_watchdog_at_close,
         test_poweroff_not_sticky, test_exit_writes_ok, test_open_left_set]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ppsspp", required=True, type=Path)
    ap.add_argument("--prx", type=Path, help="the build to test (not with --zip)")
    ap.add_argument("--ui", type=Path, help="rubi_ui.prx (the overlay module) to install beside the PRX")
    ap.add_argument("--probe-prx", type=Path, help="the debug build's test module, rubi_probe.prx")
    ap.add_argument("--zip", type=Path, help="test a release zip, installed as a user would")
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("--build", choices=["selftest", "release", "debug"], default="selftest")
    ap.add_argument("-k", default="")
    ap.add_argument("--keep", type=Path, help="copy each test's plugin folder here")
    args = ap.parse_args()
    if not args.zip and not args.prx:
        ap.error("--prx or --zip is required")
    tests, label = ([test_zip_install], f"zip {args.zip.name}") if args.zip else (TESTS, args.build)
    failed = ran = 0
    for t in tests:
        if args.k and args.k not in t.__name__:
            continue
        if not args.zip and args.build != "selftest" and t.__name__ in SELFTEST_ONLY:
            continue
        if not args.zip and args.build == "debug" and t.__name__ in OVERLAY_ONLY:
            continue
        if not args.zip and args.build != "debug" and t.__name__ in DEBUG_ONLY:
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
    print(f"ppsspp {label}: {ran - failed} passed, {failed} failed")
    sys.exit(1 if failed or ran == 0 else 0)


if __name__ == "__main__":
    main()
