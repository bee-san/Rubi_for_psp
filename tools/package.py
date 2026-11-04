#!/usr/bin/env python3
"""The release zips of Rubi for PSP, from a checkout and the gate's builds (design §15; INSTALL.md;
tools/release_layout.py has the layout).

  python3 tools/package.py --assets  [--prx-dir build/psp] [-o build/package] [--cache DIR]
  python3 tools/package.py --standin [--prx-dir build/psp] [-o build/package]

Writes Rubi-PSP-<version>.zip (the release build: the main download) and Rubi-PSP-<version>-debug.zip (the debug
build, its memory probe and test module), and SHA256SUMS of both, into the output directory. The PRX files are the
gate's (build/psp/release/rubi.prx, build/psp/debug/rubi.prx, build/psp/probe/rubi_probe.prx); each is checked to be the
build it is packaged as. The self-test build is never packaged.

--assets: the pinned model and dictionaries, fetched by URL into the cache (RUBI_ASSETS, default
~/.cache/rubi-psp-assets: never the repository) and checked by size and SHA-256 before use. --standin: small
stand-ins with the same names and no download, for the gate's package lane; their zips end in -standin and
tools/e2e_package.py refuses them unless told otherwise. The same inputs give the same zips, byte for byte.

Optional components, as their parts start building them: --ui-prx-dir DIR (DIR/<build>/rubi_ui.prx), --hooks FILE
(hooks.bin; LunaTranslator's licence is then added), --font FILE (an .rfnt; repeatable) with --font-licence FILE (one or
more).
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_layout as L  # noqa: E402

CHUNK = 1 << 20


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(CHUNK), b""):
            h.update(block)
    return h.hexdigest()


def pinned_ok(path: Path, size: int, sha: str) -> bool:
    return path.is_file() and path.stat().st_size == size and sha256_file(path) == sha


def fetch(url: str, size: int, sha: str, dest: Path) -> Path:
    """dest when it already holds the pinned file; else url downloaded through dest.part, checked, renamed."""
    if pinned_ok(dest, size, sha):
        return dest
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_name(dest.name + ".part")
    h, n = hashlib.sha256(), 0
    print(f"  fetching {url}", flush=True)
    with urllib.request.urlopen(url, timeout=120) as src, part.open("wb") as out:
        for block in iter(lambda: src.read(CHUNK), b""):
            n += len(block)
            if n > size:
                break
            out.write(block)
            h.update(block)
    if n != size or h.hexdigest() != sha:
        part.unlink(missing_ok=True)
        raise ValueError(f"{url}: got {n} B, sha256 {h.hexdigest()}; pinned {size} B, {sha}")
    os.replace(part, dest)
    return dest


def from_release(release: dict, member: str, size: int, sha: str, cache: Path, dest: Path) -> Path:
    """A member of Rubi for Vita's pinned release zip, extracted to dest and checked against the submodule's pin."""
    if pinned_ok(dest, size, sha):
        return dest
    archive = fetch(release["url"], release["bytes"], release["sha256"], cache / Path(release["url"]).name)
    part = dest.with_name(dest.name + ".part")
    h = hashlib.sha256()
    with zipfile.ZipFile(archive) as z:
        if z.getinfo(member).file_size != size:
            raise ValueError(f"{archive}: {member} is not the pinned {size} B")
        with z.open(member) as src, part.open("wb") as out:
            for block in iter(lambda: src.read(CHUNK), b""):
                out.write(block)
                h.update(block)
    if h.hexdigest() != sha:
        part.unlink(missing_ok=True)
        raise ValueError(f"{archive}: {member} has sha256 {h.hexdigest()}, pinned {sha}")
    os.replace(part, dest)
    return dest


def real_assets(cache: Path) -> dict:
    pins = L.asset_pins()
    release = json.loads((L.ROOT / "tools" / "release_assets.json").read_text())["rubi_release"]
    out = {}
    for path in (L.MODEL, L.MODEL_ATTRIBUTION, L.VOCR6_ATTRIBUTION):
        pin = pins[path]
        out[path] = fetch(pin["url"], pin["bytes"], pin["sha256"], cache / Path(path).name)
    for path in (L.DICT, L.NAMES):
        pin, name = pins[path], Path(path).name
        out[path] = from_release(release, release["members"][name], pin["bytes"], pin["sha256"], cache, cache / name)
    return out


def check_prx(path: Path, variant: str, ver: str, what: str):
    data = path.read_bytes()
    if data[:4] != b"\x7fELF":
        raise ValueError(f"{path}: not a PRX built by pspsdk (no ELF header)")
    if what == "rubi.prx":
        if ver.encode() not in data:
            raise ValueError(f"{path}: does not hold version {ver} (plugin/rubi.h)")
        if (L.DEBUG_MARKER in data) != (variant == "debug"):
            raise ValueError(f"{path}: is {'the debug' if L.DEBUG_MARKER in data else 'not the debug'} build, packaged "
                             f"as the {variant} zip")
    elif b"rubi_probe" not in data:
        raise ValueError(f"{path}: is not the probe's test module")


def source_revision() -> str:
    try:
        rev = subprocess.run(["git", "-C", str(L.ROOT), "rev-parse", "HEAD"], check=True, capture_output=True,
                             text=True).stdout.strip()
        dirty = subprocess.run(["git", "-C", str(L.ROOT), "status", "--porcelain", "--untracked-files=no"],
                               check=True, capture_output=True, text=True).stdout.strip()
        return rev + ("+uncommitted" if dirty else "")
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def describe(path: str, src, pins: dict, standin: bool, variant: str) -> str:
    """Where a file came from, for MANIFEST.json (paths relative to the checkout, so the manifest is the same on any
    machine)."""
    if path in L.ASSETS:
        return "stand-in (tools/release_layout.py)" if standin else pins[path].get("url") or pins[path]["from"]
    if path == L.DATA + "config.ini":
        return f"docs/config.example.ini, log_level = {'debug' if variant == 'debug' else 'normal'}"
    if path == L.PLUGIN_INI_PATH:
        return "tools/release_layout.py PLUGIN_INI"
    if path == L.DATA + "rubi.prx":
        return f"the gate's build/psp/{L.BUILD_OF[variant]}/rubi.prx"
    if path == L.DATA + "rubi_probe.prx":
        return "the gate's build/psp/probe/rubi_probe.prx"
    if isinstance(src, Path):
        try:
            return src.resolve().relative_to(L.ROOT).as_posix()
        except ValueError:
            return src.name
    return "generated"


def entries_for(variant: str, args, assets: dict) -> dict:
    build = L.BUILD_OF[variant]
    e = {L.DATA + "rubi.prx": args.prx_dir / build / "rubi.prx"}
    if variant == "debug":
        e[L.DATA + "rubi_probe.prx"] = args.prx_dir / "probe" / "rubi_probe.prx"
    if args.ui_prx_dir:
        e[L.DATA + "rubi_ui.prx"] = args.ui_prx_dir / build / "rubi_ui.prx"
    if args.hooks:
        e[L.DATA + "hooks.bin"] = args.hooks
    for f in args.font:
        e[L.DATA + f.name] = f
    for f in args.font_licence:
        e[L.DATA + "licences/" + f.name] = f
    e[L.DATA + "config.ini"] = L.config_text(variant)
    e[L.PLUGIN_INI_PATH] = L.PLUGIN_INI.encode()
    e["INSTALL.md"] = L.ROOT / "INSTALL.md"
    e.update(L.licence_files(hooks=bool(args.hooks)))
    e.update(assets)
    for path, src in e.items():
        if isinstance(src, Path) and not src.is_file():
            raise FileNotFoundError(f"{path}: {src} is missing")
    return e


def write_zip(out: Path, entries: dict):
    """Sorted entries, each dated FIXED_TIME, mode 0644, deflated at zlib's default level: the same entries give the
    same bytes."""
    part = out.with_name(out.name + ".part")
    with zipfile.ZipFile(part, "w", compression=zipfile.ZIP_DEFLATED) as z:
        for name in sorted(entries):
            src = entries[name]
            zi = zipfile.ZipInfo(name, date_time=L.FIXED_TIME)
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.create_system = 3
            zi.external_attr = 0o100644 << 16
            if isinstance(src, bytes):
                z.writestr(zi, src)
            else:
                with src.open("rb") as f, z.open(zi, "w") as w:
                    for block in iter(lambda: f.read(CHUNK), b""):
                        w.write(block)
    os.replace(part, out)


def package(variant: str, args, assets: dict, pins: dict, ver: str, rev: str) -> Path:
    entries = entries_for(variant, args, assets)
    check_prx(entries[L.DATA + "rubi.prx"], variant, ver, "rubi.prx")
    if variant == "debug":
        check_prx(entries[L.DATA + "rubi_probe.prx"], variant, ver, "rubi_probe.prx")
    name = L.zip_name(ver, variant, args.standin)
    files = {}
    for path in sorted(entries):
        src = entries[path]
        if isinstance(src, bytes):
            files[path] = {"bytes": len(src), "sha256": hashlib.sha256(src).hexdigest()}
        else:
            files[path] = {"bytes": src.stat().st_size, "sha256": sha256_file(src)}
        files[path]["from"] = describe(path, src, pins, args.standin, variant)
    components = (["ui"] if args.ui_prx_dir else []) + (["hooks"] if args.hooks else [])
    manifest = {
        "name": "Rubi for PSP",
        "version": ver,
        "variant": variant,
        "build": L.BUILD_OF[variant],
        "standin": bool(args.standin),
        "source_revision": rev,
        "zip": name,
        "licence": "GPL-3.0-only for the programs; SEPLUGINS/rubi/licences/README.md has every file's",
        "components": components,
        "fonts": sorted(f.name for f in args.font),
        "font_licences": sorted(f.name for f in args.font_licence),
        "unpacked_bytes": sum(f["bytes"] for f in files.values()),
        "files": files,
    }
    entries["MANIFEST.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode()
    sums = {p: (f["sha256"]) for p, f in files.items()}
    sums["MANIFEST.json"] = hashlib.sha256(entries["MANIFEST.json"]).hexdigest()
    entries["SHA256SUMS"] = "".join(f"{sums[p]}  {p}\n" for p in sorted(sums)).encode()
    expected = L.expected_files(variant, components, manifest["fonts"], manifest["font_licences"])
    if set(entries) != expected:
        raise ValueError(f"{name}: the layout differs: extra {sorted(set(entries) - expected)}, missing "
                         f"{sorted(expected - set(entries))}")
    out = args.output / name
    write_zip(out, entries)
    print(f"  {name}: {out.stat().st_size:,} B, {len(entries)} files, {manifest['unpacked_bytes']:,} B unpacked")
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--assets", action="store_true", help="the pinned model and dictionaries (download, cache)")
    mode.add_argument("--standin", action="store_true", help="small stand-ins (no download): the gate's mode")
    ap.add_argument("--prx-dir", type=Path, default=L.ROOT / "build" / "psp")
    ap.add_argument("-o", "--output", type=Path, default=L.ROOT / "build" / "package")
    ap.add_argument("--cache", type=Path,
                    default=Path(os.environ.get("RUBI_ASSETS", Path.home() / ".cache" / "rubi-psp-assets")))
    ap.add_argument("--variant", choices=["normal", "debug", "both"], default="both")
    ap.add_argument("--source-revision", help="the commit to record (default: git rev-parse HEAD)")
    ap.add_argument("--ui-prx-dir", type=Path)
    ap.add_argument("--hooks", type=Path)
    ap.add_argument("--font", type=Path, action="append", default=[])
    ap.add_argument("--font-licence", type=Path, action="append", default=[])
    args = ap.parse_args()
    if args.font and not args.font_licence:
        ap.error("--font needs its licence file (--font-licence)")
    if args.cache.resolve().is_relative_to(L.ROOT.resolve()) and not args.standin:
        ap.error("the asset cache must be outside the repository (AGENTS.md: assets are never committed)")
    ver, rev = L.version(), args.source_revision or source_revision()
    pins = L.asset_pins()
    assets = L.standin_assets() if args.standin else real_assets(args.cache)
    args.output.mkdir(parents=True, exist_ok=True)
    variants = ["normal", "debug"] if args.variant == "both" else [args.variant]
    print(f"package {ver} ({rev}){' with stand-in assets' if args.standin else ''}:")
    zips = [package(v, args, assets, pins, ver, rev) for v in variants]
    (args.output / "SHA256SUMS").write_text("".join(f"{sha256_file(z)}  {z.name}\n" for z in zips))
    print(f"package: {len(zips)} zips and SHA256SUMS in {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
