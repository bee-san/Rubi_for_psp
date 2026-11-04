#!/usr/bin/env python3
"""tools/package.py and tools/e2e_package.py (run by ctest as `package`): the stand-in zips of both variants pass the
end-to-end check, the same inputs give the same bytes, and every way a zip can be wrong fails the check. The PRX files
are small fakes with the markers the tools read, so this needs no pspdev."""
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import release_layout as L  # noqa: E402

VER = L.version()
FAILS = 0


def expect(cond, what, out=""):
    global FAILS
    if not cond:
        FAILS += 1
        print(f"FAIL {what}\n{out}")


def run(*cmd):
    return subprocess.run([sys.executable, *map(str, cmd)], capture_output=True, text=True)


def fake_builds(d: Path, swap=False) -> Path:
    """build/psp as the gate leaves it: release/ and debug/ rubi.prx, probe/rubi_probe.prx (swap: the two builds
    exchanged)."""
    release = b"\x7fELF fake release rubi.prx " + VER.encode() + b" (release)\0"
    debug = b"\x7fELF fake debug rubi.prx " + VER.encode() + b" (debug) " + L.DEBUG_MARKER + b"\0"
    for sub, data in (("release", debug if swap else release), ("debug", release if swap else debug)):
        (d / sub).mkdir(parents=True, exist_ok=True)
        (d / sub / "rubi.prx").write_bytes(data)
    (d / "probe").mkdir(parents=True, exist_ok=True)
    (d / "probe" / "rubi_probe.prx").write_bytes(b"\x7fELF fake rubi_probe test module\0")
    return d


def package(prx: Path, out: Path, *extra):
    return run(ROOT / "tools" / "package.py", "--standin", "--prx-dir", prx, "-o", out, "--source-revision", "test",
               *extra)


def e2e(z: Path, prx: Path, *extra):
    return run(ROOT / "tools" / "e2e_package.py", z, "--prx-dir", prx, *extra)


def rewrite(src: Path, dst: Path, change, consistent=True, date=L.FIXED_TIME):
    """dst: src's entries with change(entries) applied; consistent: MANIFEST.json and SHA256SUMS recomputed, so only
    the independent checks can catch the change."""
    with zipfile.ZipFile(src) as z:
        entries = {n: z.read(n) for n in z.namelist()}
    change(entries)
    if consistent and "MANIFEST.json" in entries:
        m = json.loads(entries["MANIFEST.json"])
        m["files"] = {p: {"bytes": len(b), "sha256": hashlib.sha256(b).hexdigest(), "from": "test"}
                      for p, b in entries.items() if p not in ("MANIFEST.json", "SHA256SUMS")}
        entries["MANIFEST.json"] = json.dumps(m, indent=2, sort_keys=True).encode()
        sums = {p: hashlib.sha256(b).hexdigest() for p, b in entries.items() if p != "SHA256SUMS"}
        entries["SHA256SUMS"] = "".join(f"{sums[p]}  {p}\n" for p in sorted(sums)).encode()
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(entries):
            zi = zipfile.ZipInfo(n, date_time=date)
            zi.external_attr = 0o100644 << 16
            z.writestr(zi, entries[n])
    return dst


def main() -> int:
    t = Path(tempfile.mkdtemp(prefix="rubi-package-"))
    prx = fake_builds(t / "psp")
    normal, debug = t / "out" / L.zip_name(VER, "normal", True), t / "out" / L.zip_name(VER, "debug", True)

    r = package(prx, t / "out")
    expect(r.returncode == 0 and normal.is_file() and debug.is_file(), "the stand-in zips are built", r.stdout + r.stderr)
    sums = (t / "out" / "SHA256SUMS").read_text() if (t / "out" / "SHA256SUMS").exists() else ""
    expect(normal.name in sums and debug.name in sums, "SHA256SUMS lists both zips", sums)
    for a, b in ((normal, debug), (debug, normal)):
        r = e2e(a, prx, "--allow-standin", "--other", b)
        expect(r.returncode == 0 and "PASS" in r.stdout, f"e2e passes {a.name}", r.stdout + r.stderr)

    # the layout: the debug zip has the test module and log_level = debug, the normal zip neither; no "memory ="
    with zipfile.ZipFile(normal) as zn, zipfile.ZipFile(debug) as zd:
        expect(L.DATA + "rubi_probe.prx" in zd.namelist() and L.DATA + "rubi_probe.prx" not in zn.namelist(),
               "only the -debug zip has rubi_probe.prx")
        expect(b"\nlog_level = debug " in zd.read(L.DATA + "config.ini") and
               b"\nlog_level = normal " in zn.read(L.DATA + "config.ini"), "config.ini's log_level per variant")
        expect(b"memory" not in zn.read(L.PLUGIN_INI_PATH) and
               b"filename = ../../../SEPLUGINS/rubi/rubi.prx" in zn.read(L.PLUGIN_INI_PATH), "plugin.ini")
        m = json.loads(zd.read("MANIFEST.json"))
        expect(m["variant"] == "debug" and m["standin"] and m["version"] == VER and m["source_revision"] == "test",
               "MANIFEST.json's fields", json.dumps(m)[:400])
        expect(zd.read("INSTALL.md") == (ROOT / "INSTALL.md").read_bytes(), "INSTALL.md is the checkout's")

    # the same inputs give the same bytes
    r = package(prx, t / "again")
    expect(r.returncode == 0 and (t / "again" / normal.name).read_bytes() == normal.read_bytes() and
           (t / "again" / debug.name).read_bytes() == debug.read_bytes(), "the zips are reproducible", r.stderr)

    # package.py refuses builds that are not what they are packaged as, and a font without its licence
    r = package(fake_builds(t / "swapped", swap=True), t / "bad")
    expect(r.returncode != 0 and "packaged as the normal zip" in (r.stdout + r.stderr), "a debug PRX as normal fails",
           r.stdout + r.stderr)
    shutil.rmtree(t / "noprobe", ignore_errors=True)
    shutil.copytree(prx, t / "noprobe")
    (t / "noprobe" / "probe" / "rubi_probe.prx").unlink()
    r = package(t / "noprobe", t / "bad2")
    expect(r.returncode != 0 and "rubi_probe.prx" in r.stderr, "a missing test module fails", r.stdout + r.stderr)
    (t / "f.rfnt").write_bytes(b"font")
    r = package(prx, t / "bad3", "--font", t / "f.rfnt")
    expect(r.returncode != 0 and "--font-licence" in r.stderr, "a font without its licence is refused", r.stderr)
    r = run(ROOT / "tools" / "package.py", "--assets", "--cache", ROOT / "build" / "cache", "--prx-dir", prx, "-o",
            t / "bad4")
    expect(r.returncode != 0 and "outside the repository" in r.stderr, "an asset cache inside the repo is refused",
           r.stderr)
    # optional components: hooks.bin brings LunaTranslator's licence, a font its own
    (t / "hooks.bin").write_bytes(b"RHK1 fake catalogue")
    (t / "FONT-LICENSE.txt").write_text("a font licence\n")
    r = package(prx, t / "opt", "--hooks", t / "hooks.bin", "--font", t / "f.rfnt", "--font-licence",
                t / "FONT-LICENSE.txt", "--variant", "normal")
    with zipfile.ZipFile(t / "opt" / normal.name) as z:
        names = set(z.namelist())
    expect(r.returncode == 0 and {L.DATA + "hooks.bin", L.DATA + "licences/LunaTranslator-GPL-3.0.txt",
                                  L.DATA + "f.rfnt", L.DATA + "licences/FONT-LICENSE.txt"} <= names,
           "hooks.bin and a font ship with their licences", r.stdout + r.stderr)
    r = e2e(t / "opt" / normal.name, prx, "--allow-standin")
    expect(r.returncode == 0, "e2e passes a zip with the optional components", r.stdout)

    # e2e fails every way a zip can be wrong
    bad = t / "bad"
    bad.mkdir(exist_ok=True)

    def flip(e):
        e[L.DICT] = b"X" + e[L.DICT][1:]
    cases = [
        ("a changed file (MANIFEST.json and SHA256SUMS left as they were)", normal, flip, False, "SHA256SUMS says"),
        ("a changed file, the zip's own lists recomputed", normal, flip, True, "differs from the gate's stand-in"),
        ("a missing licence", normal, lambda e: e.pop(L.DATA + "licences/EUPL-1.2.txt"), True, "EUPL-1.2.txt: missing"),
        ("an extra file", normal, lambda e: e.update({L.DATA + "extra.txt": b"x"}), True, "not part of a normal"),
        ("plugin.ini with memory =", normal,
         lambda e: e.update({L.PLUGIN_INI_PATH: L.PLUGIN_INI.replace("name =", "memory = 64\nname =").encode()}),
         True, "'memory =' line"),
        ("a path outside the zip", normal, lambda e: e.update({"../evil.txt": b"x"}), True,
         "not a plain relative file path"),
        ("a file outside the layout's roots", normal, lambda e: e.update({"PSP/GAME/x.prx": b"x"}), True,
         "outside SEPLUGINS/rubi/"),
        ("a PRX that is not the gate's build", normal,
         lambda e: e.update({L.DATA + "rubi.prx": b"\x7fELF another build " + VER.encode()}), True,
         "is not the gate's build"),
        ("the debug zip's config.ini with log_level = normal", debug,
         lambda e: e.update({L.DATA + "config.ini": L.config_text("normal")}), True,
         "config.ini: differs from docs/config.example.ini for the debug zip"),
        ("a different INSTALL.md", normal, lambda e: e.update({"INSTALL.md": b"# old guide\n"}), True,
         "INSTALL.md: differs"),
    ]
    for i, (what, src, change, consistent, want) in enumerate(cases):
        (bad / str(i)).mkdir()
        z = rewrite(src, bad / str(i) / src.name, change, consistent)
        r = e2e(z, prx, "--allow-standin")
        expect(r.returncode == 1 and want in r.stdout, f"e2e fails {what}", r.stdout + r.stderr)
    (bad / "date").mkdir()
    z = rewrite(normal, bad / "date" / normal.name, lambda e: None, True, date=(2025, 6, 1, 12, 0, 0))
    r = e2e(z, prx, "--allow-standin")
    expect(r.returncode == 1 and "is not the packager's fixed one" in r.stdout, "e2e fails another date", r.stdout)
    r = e2e(normal, prx)
    expect(r.returncode == 1 and "never a release" in r.stdout, "e2e refuses a stand-in zip without --allow-standin",
           r.stdout)
    r = e2e(normal, fake_builds(t / "swapped2", swap=True), "--allow-standin")
    expect(r.returncode == 1 and "is not the gate's build" in r.stdout, "e2e compares with the gate's builds", r.stdout)
    r = e2e(normal, prx, "--allow-standin", "--other", normal)
    expect(r.returncode == 1 and "both zips are the normal variant" in r.stdout, "--other needs the other variant",
           r.stdout)
    (bad / "renamed").mkdir()
    shutil.copy(debug, bad / "renamed" / normal.name)
    r = e2e(bad / "renamed" / normal.name, prx, "--allow-standin")
    expect(r.returncode == 1 and "is named" in r.stdout, "a zip under the other variant's name fails", r.stdout)

    # the real assets' pins come from the submodule (no download here)
    pins = L.asset_pins()
    expect(pins[L.MODEL]["bytes"] == 819792 and pins[L.DICT]["bytes"] == 157298688 and
           pins[L.NAMES]["bytes"] == 10358784 and pins[L.MODEL]["url"].startswith("https://github.com/bee-san/"),
           "the asset pins", json.dumps(pins)[:500])
    expect((ROOT / "docs" / "install.md").read_bytes() == (ROOT / "INSTALL.md").read_bytes(),
           "docs/install.md is INSTALL.md")
    shutil.rmtree(t, ignore_errors=True)
    print("package: " + ("FAIL" if FAILS else "PASS"))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
