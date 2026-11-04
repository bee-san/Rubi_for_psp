#!/usr/bin/env python3
"""PPSSPP-headless test of the dictionary on the PSP side (docs/design.md §8, §14; docs/dictionary.md).

PPSSPPHeadless boots fakevn with rubi.prx and the dictionary's self-test module (ui/dicttest, rubi_dicttest.prx) as a
second plugin. At its start the module reads dictcases.txt from Rubi's data directory and runs every case through
ui/dict.c and ui/readings.c, built with psp-gcc, on the dictionaries in the data directory's dict/, reading them with
the PSP's kernel file calls (PPSSPP's); its lines go to log.txt. The test checks them against the same expectations
host/tests/test_dict.c checks the host's against (tests/dict/cases.tsv): the same spans and entries, the same file
reads, the same readings range by range as for the whole text, the stopped range computed again, every file closed.

  python3 tests/ppsspp/dict.py --ppsspp PATH --prx build/psp/selftest/rubi.prx --disc fakevn/disc \\
      --dicttest build/psp/dicttest/rubi_dicttest.prx [--keep DIR]

With --dicts DIR (holding plaintext.vjdict and vndb-names.vjdict: the real ones, release assets, never in the
repository) and --cases FILE it runs those instead and prints PPSSPP's figures without checking expectations
(--bench). PPSSPP figures are emulator figures: its sceIoRead takes 1 us per 100 bytes and at least 100 us
[cited: PPSSPP 1.20.4 Core/HLE/sceIo.cpp:1044-1057], not a Memory Stick's time.
"""
import argparse
import re
import shutil
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PLUGIN_INI = """[options]
version = 1
type = prx
filename = rubi_dicttest.prx
name = Rubi for PSP dictionary self-test

[games]
ALL = true
"""


def expectations(cases: Path):
    lookups, readings = {}, {}
    for line in cases.read_text("utf-8").splitlines():
        f = line.split("\t")
        if f[0] == "lookup" and len(f) >= 8:
            lookups[f[1]] = f
        elif f[0] == "readings" and len(f) >= 4:
            readings[f[1]] = f
    return lookups, readings


def boot_dict(args, cases: Path, dicts: Path = None):
    def setup(home: Path, data: Path):
        d = data / "dict"
        if dicts:
            d.mkdir()
            for name in ("plaintext.vjdict", "vndb-names.vjdict"):
                if (dicts / name).exists():
                    (d / name).symlink_to((dicts / name).resolve())  # 168 MB: not copied
        else:
            run_fixture(d)
        shutil.copy(cases, data / "dictcases.txt")
        plugin = home / ".ppsspp" / "PSP" / "PLUGINS" / "rubidicttest"
        plugin.mkdir(parents=True)
        shutil.copy(args.dicttest, plugin / "rubi_dicttest.prx")
        (plugin / "plugin.ini").write_text(PLUGIN_INI)
    return run.boot(args, {}, timeout_s=args.timeout, setup=setup)


def run_fixture(out: Path):
    import subprocess
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_dict_fixture.py"), "-o", str(out)], check=True,
                   capture_output=True)


def lines_of(log: str, kind: str):
    out = {}
    for line in log.splitlines():
        m = re.match(r"\[\d+\.\d+\] (.*)$", line)
        if not m:
            continue
        f = m.group(1).split("\t")
        if f[0] == kind and len(f) > 2 and f[1] not in out:
            out[f[1]] = f
    return out


def test_dict_lookups(args):
    """The cases file's lookups and readings in PPSSPP, as the host test expects them."""
    cases = ROOT / "tests" / "dict" / "cases.tsv"
    r = boot_dict(args, cases)
    log = r.text("log.txt")
    lookups, readings = expectations(cases)
    got, got_r = lines_of(log, "dictcase"), lines_of(log, "dictreadings")
    run.check("dict: self-test done" in log, "the self-test module did not finish (log.txt)", r)
    run.check(re.search(r"dict: \d+ cases; \d+ files open before the close, 0 after", log),
              "every file closed after the self-test", r)
    bad = []
    for cid, f in lookups.items():
        g = got.get(cid)
        if not g or len(g) < 12:
            bad.append(f"{cid}: no result line")
            continue
        want = (f[4], f[5], f[6], f[7])
        have = (g[3], g[4], g[5], g[7])
        if g[2] != "0" or want != have:
            bad.append(f"{cid}: rc {g[2]} span/spelling/reading/reads {have}, expected {want}")
    for cid, f in readings.items():
        g = got_r.get(cid)
        if not g or len(g) < 11:
            bad.append(f"readings {cid}: no result line")
            continue
        if g[2] != "0" or g[3] != f[3] or g[10] != "whole-same" or int(g[9]) < 1:
            bad.append(f"readings {cid}: rc {g[2]} '{g[3]}' {g[10]} restarted {g[9]}, expected '{f[3]}'")
    run.check(not bad, "PPSSPP's results differ from the host's:\n  " + "\n  ".join(bad), r)
    peaks = [int(g[11]) for g in got.values() if len(g) >= 12]
    scratch = [int(g[8]) for g in got_r.values() if len(g) >= 11]
    r.summary = (f"dict {len(got)} lookups and {len(got_r)} readings as on the host; arena peak {max(peaks)} B, "
                 f"readings scratch peak {max(scratch)} B (PPSSPP)")
    return r


def bench(args):
    """The given cases on the given dictionaries; PPSSPP's figures, no expectations."""
    r = boot_dict(args, Path(args.cases), Path(args.dicts))
    log = r.text("log.txt")
    got, got_r = lines_of(log, "dictcase"), lines_of(log, "dictreadings")
    if args.keep:
        shutil.copytree(r.dir, args.keep / "bench", dirs_exist_ok=True, ignore=shutil.ignore_patterns("*.vjdict"))
    if not got:
        print(log[-4000:])
        print("no results")
        return 1
    reads = [int(g[7]) for g in got.values()]
    us = [int(g[10]) for g in got.values()]
    peak = [int(g[11]) for g in got.values()]
    found = sum(1 for g in got.values() if g[3])
    print(f"lookups: {len(got)}, {found} with an entry; reads a lookup median {statistics.median(reads):.0f}, "
          f"mean {statistics.mean(reads):.1f}, max {max(reads)}; PPSSPP time a lookup median "
          f"{statistics.median(us) / 1000:.1f} ms, mean {statistics.mean(us) / 1000:.1f} ms, max {max(us) / 1000:.1f} ms;"
          f" arena peak {max(peak)} B")
    for cid, g in got_r.items():
        print(f"readings {cid}: {g[4]} ranges, {g[5]} lookups, {g[6]} reads, {int(g[7]) / 1000:.0f} ms PPSSPP, "
              f"scratch peak {g[8]} B, {g[10]}; {g[3][:120]}")
    done = re.search(r"dict: self-test done: (\d+) cases in (\d+) ms", log)
    if done:
        print(f"all cases: {done.group(2)} ms PPSSPP")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ppsspp", required=True, type=Path)
    ap.add_argument("--prx", required=True, type=Path)
    ap.add_argument("--disc", required=True, type=Path)
    ap.add_argument("--dicttest", required=True, type=Path)
    ap.add_argument("--dicts", type=Path, help="real dictionaries (bench)")
    ap.add_argument("--cases", type=Path, help="a cases file (bench)")
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--keep", type=Path)
    args = ap.parse_args()
    args.build = "selftest"
    if args.dicts:
        sys.exit(bench(args))
    try:
        r = test_dict_lookups(args)
        print(f"PASS test_dict_lookups: {r.summary}")
        if args.keep:
            shutil.copytree(r.dir, args.keep / "test_dict_lookups", dirs_exist_ok=True)
        shutil.rmtree(r.home, ignore_errors=True)
        print("ppsspp dict: 1 passed, 0 failed")
    except Exception as e:  # noqa: BLE001 - report the failure, then fail the run
        print(f"FAIL test_dict_lookups: {e}")
        print("ppsspp dict: 0 passed, 1 failed")
        sys.exit(1)


if __name__ == "__main__":
    main()
