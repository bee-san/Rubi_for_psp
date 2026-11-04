#!/usr/bin/env python3
"""The release zip's end-to-end check (design §15; tools/release_layout.py has the layout).

  python3 tools/e2e_package.py ZIP [--prx-dir build/psp] [--other ZIP] [--allow-standin] [--ui-prx-dir DIR]

Unpacks ZIP and checks every file, its size and its SHA-256 three ways: against the zip's MANIFEST.json, against its
SHA256SUMS, and against what the checkout says the file must be:
  - rubi.prx and rubi_probe.prx are the gate's builds in --prx-dir (release/ for the normal zip, debug/ and probe/ for
    the -debug zip), and rubi.prx holds the debug build's marker exactly when the zip is the -debug one;
  - the model and the dictionaries match their pins (the submodule's tools/prepare_ocr.py and manifests), or, with
    --allow-standin only, the gate's stand-ins;
  - config.ini, plugin.ini (no "memory ="), INSTALL.md and every licence and attribution file are the checkout's;
  - nothing is missing and nothing else is there; no entry has an absolute or ".." path; every entry has the fixed date
    and mode the packager writes.
--other ZIP: the other variant's zip, which must differ from this one only in rubi.prx, rubi_probe.prx and config.ini.
Run it from a checkout of the zip's commit (MANIFEST.json's source_revision): the checkout's files are the reference.
"""
import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_layout as L  # noqa: E402


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def git_head() -> str:
    try:
        return subprocess.run(["git", "-C", str(L.ROOT), "rev-parse", "HEAD"], check=True, capture_output=True,
                              text=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def read_manifest(z: zipfile.ZipFile) -> dict:
    return json.loads(z.read("MANIFEST.json"))


def check_names(z: zipfile.ZipFile, errors: list):
    names = z.namelist()
    if len(names) != len(set(names)):
        errors.append("duplicate entries")
    for info in z.infolist():
        n = info.filename
        parts = PurePosixPath(n).parts
        if n.startswith("/") or "\\" in n or ".." in parts or n.endswith("/") or not parts:
            errors.append(f"{n!r}: not a plain relative file path")
        elif not (n.startswith(L.DATA) or n == L.PLUGIN_INI_PATH or n in L.ROOT_FILES):
            errors.append(f"{n}: outside SEPLUGINS/rubi/, PSP/PLUGINS/rubi/plugin.ini and the root's "
                          f"{', '.join(L.ROOT_FILES)}")
        if info.date_time != L.FIXED_TIME or (info.external_attr >> 16) & 0o777 != 0o644:
            errors.append(f"{n}: date {info.date_time} or mode {oct((info.external_attr >> 16) & 0o777)} is not the "
                          "packager's fixed one")
    bad = z.testzip()
    if bad:
        errors.append(f"{bad}: its CRC does not match")


def check_zip(path: Path, args, errors: list) -> dict:
    with zipfile.ZipFile(path) as z:
        check_names(z, errors)
        if errors:
            return {}
        try:
            m = read_manifest(z)
        except (KeyError, ValueError) as e:
            errors.append(f"MANIFEST.json: {e}")
            return {}
        tmp = tempfile.TemporaryDirectory(prefix="rubi-e2e-")
        z.extractall(tmp.name)
    root = Path(tmp.name)
    variant, standin = m.get("variant"), m.get("standin")
    ver = L.version()
    if variant not in L.VARIANTS or not isinstance(standin, bool):
        errors.append(f"MANIFEST.json: variant {variant!r}, standin {standin!r}")
        return m
    head = git_head()
    if head and m.get("source_revision", "").split("+")[0] not in (head, "test"):
        print(f"note: {path.name} was packaged from {m.get('source_revision')}; this checkout is {head}")
    if m.get("version") != ver:
        errors.append(f"MANIFEST.json: version {m.get('version')!r}, the checkout's plugin/rubi.h says {ver}")
    want_name = L.zip_name(ver, variant, standin)
    if path.name != want_name or m.get("zip") != want_name:
        errors.append(f"the zip is named {path.name} (MANIFEST.json: {m.get('zip')}); a {variant}"
                      f"{' stand-in' if standin else ''} zip of {ver} is {want_name}")
    if standin and not args.allow_standin:
        errors.append("a stand-in zip (its model and dictionaries are not the real files): never a release; "
                      "--allow-standin checks it as the gate's test")
    components = m.get("components", [])
    expected = L.expected_files(variant, components, m.get("fonts", []), m.get("font_licences", []))
    present = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    for p in sorted(expected - present):
        errors.append(f"{p}: missing")
    for p in sorted(present - expected):
        errors.append(f"{p}: not part of a {variant} release")
    files = m.get("files", {})
    if set(files) != expected - {"MANIFEST.json", "SHA256SUMS"}:
        errors.append(f"MANIFEST.json lists {sorted(set(files) ^ (expected - {'MANIFEST.json', 'SHA256SUMS'}))} "
                      "differently from the layout")
    sums = {}
    for line in (root / "SHA256SUMS").read_text().splitlines() if (root / "SHA256SUMS").exists() else []:
        digest, _, name = line.partition("  ")
        sums[name] = digest
    if set(sums) != present - {"SHA256SUMS"}:
        errors.append(f"SHA256SUMS covers {sorted(set(sums) ^ (present - {'SHA256SUMS'}))} differently from the zip")
    actual = {p: sha256(root / p) for p in present}
    for p in sorted(present - {"SHA256SUMS"}):
        if sums.get(p) != actual[p]:
            errors.append(f"{p}: SHA256SUMS says {sums.get(p)}, the file is {actual[p]}")
        if p in files and (files[p].get("sha256") != actual[p] or files[p].get("bytes") != (root / p).stat().st_size):
            errors.append(f"{p}: MANIFEST.json says {files[p].get('bytes')} B {files[p].get('sha256')}, the file is "
                          f"{(root / p).stat().st_size} B {actual[p]}")

    def same(p: str, want, what: str):
        if p not in present:
            return
        got = (root / p).read_bytes()
        want_bytes = want.read_bytes() if isinstance(want, Path) else want
        if got != want_bytes:
            errors.append(f"{p}: differs from {what}")

    # the programs: the gate's builds, and the build each zip says it is
    build = L.BUILD_OF[variant]
    gate = {L.DATA + "rubi.prx": args.prx_dir / build / "rubi.prx"}
    if variant == "debug":
        gate[L.DATA + "rubi_probe.prx"] = args.prx_dir / "probe" / "rubi_probe.prx"
    if "ui" in components:
        if not args.ui_prx_dir:
            errors.append("rubi_ui.prx: give --ui-prx-dir to check it against the gate's build")
        else:
            gate[L.DATA + "rubi_ui.prx"] = args.ui_prx_dir / build / "rubi_ui.prx"
    for p, built in gate.items():
        if not built.is_file():
            errors.append(f"{p}: the gate's build {built} is missing")
        elif p in present and actual[p] != sha256(built):
            errors.append(f"{p}: is not the gate's build {built}")
    prx = root / L.DATA / "rubi.prx"
    if prx.exists():
        data = prx.read_bytes()
        if (L.DEBUG_MARKER in data) != (variant == "debug"):
            errors.append(f"rubi.prx: {'holds' if L.DEBUG_MARKER in data else 'lacks'} the debug build's marker in a "
                          f"{variant} zip")
        if ver.encode() not in data:
            errors.append(f"rubi.prx: does not hold version {ver}")
    # the files the checkout defines
    same(L.DATA + "config.ini", L.config_text(variant), f"docs/config.example.ini for the {variant} zip")
    same(L.PLUGIN_INI_PATH, L.PLUGIN_INI.encode(), "tools/release_layout.py's plugin.ini")
    if L.PLUGIN_INI_PATH in present:
        keys = [ln.split("=")[0].strip().lower() for ln in (root / L.PLUGIN_INI_PATH).read_text().splitlines() if "=" in ln]
        if "memory" in keys:
            errors.append("plugin.ini: has a 'memory =' line, which changes the game's memory under PPSSPP")
    same("INSTALL.md", L.ROOT / "INSTALL.md", "the checkout's INSTALL.md")
    for p, src in L.licence_files(hooks="hooks" in components).items():
        same(p, src, src.relative_to(L.ROOT).as_posix())
    # the assets
    if standin:
        for p, data in L.standin_assets().items():
            same(p, data, "the gate's stand-in")
    else:
        for p, pin in L.asset_pins().items():
            if p in present and ((root / p).stat().st_size != pin["bytes"] or actual[p] != pin["sha256"]):
                errors.append(f"{p}: {(root / p).stat().st_size} B {actual[p]}; pinned {pin['bytes']} B "
                              f"{pin['sha256']} ({pin.get('url') or pin['from']})")
    m["_sha"] = actual
    tmp.cleanup()
    return m


def compare_variants(a: dict, b: dict, errors: list):
    if not a or not b:
        return
    if a.get("variant") == b.get("variant"):
        errors.append(f"--other: both zips are the {a.get('variant')} variant")
    for k in ("version", "standin", "source_revision", "components", "fonts"):
        if a.get(k) != b.get(k):
            errors.append(f"--other: {k} differs ({a.get(k)!r}, {b.get(k)!r})")
    own = set(L.VARIANT_FILES) | {"MANIFEST.json", "SHA256SUMS"}
    sa, sb = a["_sha"], b["_sha"]
    for p in sorted((set(sa) | set(sb)) - own):
        if sa.get(p) != sb.get(p):
            errors.append(f"--other: {p} differs between the two variants")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("zip", type=Path)
    ap.add_argument("--prx-dir", type=Path, default=L.ROOT / "build" / "psp")
    ap.add_argument("--ui-prx-dir", type=Path)
    ap.add_argument("--other", type=Path, help="the other variant's zip")
    ap.add_argument("--allow-standin", action="store_true", help="accept the gate's stand-in assets")
    args = ap.parse_args()
    errors = []
    m = check_zip(args.zip, args, errors)
    if args.other:
        other_errors = []
        o = check_zip(args.other, args, other_errors)
        errors += [f"--other {args.other.name}: {e}" for e in other_errors]
        compare_variants(m, o, errors)
    for e in errors:
        print(f"ERROR {e}")
    n = len(m.get("_sha", {}))
    print(f"e2e {args.zip.name}: {n} files, {m.get('variant', '?')}{' stand-in' if m.get('standin') else ''}: "
          + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
