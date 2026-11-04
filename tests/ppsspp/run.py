#!/usr/bin/env python3
"""PPSSPP-headless tests of the resident module against fakevn (docs/design.md §14).

Each test makes a fresh HOME with PSP/PLUGINS/rubi/ (the PRX, plugin.ini, config.ini and any seeded files),
boots fakevn's disc folder in PPSSPPHeadless, and checks the files the plugin wrote (log.txt, boot.txt).
PPSSPP figures are emulator figures: these tests check behaviour, never hardware memory or timing.

  python3 tests/ppsspp/run.py --ppsspp PATH --prx build/psp/selftest/rubi.prx --disc fakevn/disc [--build selftest]
      [--probe-prx build/psp/probe/rubi_probe.prx] [-k NAME] [--keep DIR]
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
    check(len((r.dir / "boot.txt").read_bytes()) == 160 and rec.endswith("\n"), "boot.txt must be 160 B", r)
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


TESTS = [test_normal_start, test_safe_after_incomplete, test_normal_after_safe, test_sticky_safe, test_homebrew_inert,
         test_disc_id_fallback, test_disc_id_from_sfo, test_reset_with_l_r, test_hold_l, test_record_in_place,
         test_log_rotation, test_debug_probe, test_debug_skips_unfinished_step, test_debug_without_dict_or_module]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ppsspp", required=True, type=Path)
    ap.add_argument("--prx", type=Path, help="the build to test (not with --zip)")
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
