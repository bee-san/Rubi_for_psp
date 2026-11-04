"""The release zip's layout (design §15, INSTALL.md), shared by tools/package.py and tools/e2e_package.py.

The zip is a memory stick's root: SEPLUGINS/rubi/ is the data directory on a PSP (ms0:, or ef0: on a PSP Go), and
PSP/PLUGINS/rubi/plugin.ini makes PPSSPP load SEPLUGINS/rubi/rubi.prx from the same files (its filename is resolved
from PSP/PLUGINS/rubi/ [measured: PPSSPPHeadless 1.20.4, tests/ppsspp/run.py test_zip_install]). INSTALL.md,
MANIFEST.json and SHA256SUMS sit at the root, beside them.

Two variants: "normal" (the release build of rubi.prx; the main download) and "debug" (the debug build with the
memory probe and its test module, rubi_probe.prx; config.ini's log_level = debug). The self-test build is never
released. Optional components are added as the parts that make them land: rubi_ui.prx (display), hooks.bin (hooks,
with LunaTranslator's licence), the .rfnt fonts (overlay, with their licences).
"""
import importlib.util
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RUBI = ROOT / "third_party" / "Rubi_for_vita"
DATA = "SEPLUGINS/rubi/"
PLUGIN_INI_PATH = "PSP/PLUGINS/rubi/plugin.ini"
# Without "memory =": that would change the game's user memory (P2) under PPSSPP (design §15, review N6).
PLUGIN_INI = """[options]
version = 1
type = prx
filename = ../../../SEPLUGINS/rubi/rubi.prx
name = Rubi for PSP

[games]
ALL = true
"""
VARIANTS = ("normal", "debug")
BUILD_OF = {"normal": "release", "debug": "debug"}  # build/psp/<build>/rubi.prx
# A string only the debug build's rubi.prx holds (plugin/debug/dprobe.c's header line).
DEBUG_MARKER = b"debug build: memory probe"
STANDIN_MAGIC = b"RUBISTND"  # first bytes of every stand-in asset: never a dictionary or a model
FIXED_TIME = (2026, 1, 1, 0, 0, 0)  # every zip entry's date: the same files give the same zip
ROOT_FILES = ("INSTALL.md", "MANIFEST.json", "SHA256SUMS")

MODEL = DATA + "models/VOCR6.2_S_w8.vocr"
MODEL_ATTRIBUTION = DATA + "models/MODEL-ATTRIBUTION.md"
VOCR6_ATTRIBUTION = DATA + "models/VOCR6-ATTRIBUTION.md"
DICT = DATA + "dict/plaintext.vjdict"
NAMES = DATA + "dict/vndb-names.vjdict"
ASSETS = (MODEL, MODEL_ATTRIBUTION, VOCR6_ATTRIBUTION, DICT, NAMES)
# The variant's own files (everything else is the same in both zips).
VARIANT_FILES = (DATA + "rubi.prx", DATA + "rubi_probe.prx", DATA + "config.ini")


def version(root: Path = ROOT) -> str:
    m = re.search(r'#define RUBI_VERSION "([^"]+)"', (root / "plugin" / "rubi.h").read_text())
    if not m:
        raise ValueError("plugin/rubi.h has no RUBI_VERSION")
    return m.group(1)


def zip_name(ver: str, variant: str, standin: bool) -> str:
    return f"Rubi-PSP-{ver}{'-debug' if variant == 'debug' else ''}{'-standin' if standin else ''}.zip"


def licence_files(root: Path = ROOT, hooks: bool = False) -> dict:
    """zip path -> the checkout's file: the code's licences (release binaries are GPL-3.0-only, ADR-0010), the
    dictionaries' attributions and licences (JMdict's and the bundle's, VNDB's ODbL 1.0 / DbCL 1.0), their pins, and
    LunaTranslator's when hooks.bin ships."""
    rubi = root / "third_party" / "Rubi_for_vita"
    files = {
        DATA + "licences/README.md": root / "docs" / "release-licences.md",
        DATA + "licences/GPL-3.0.txt": root / "LICENSE",
        DATA + "licences/EUPL-1.2.txt": rubi / "LICENSE",
        DATA + "dict/plaintext-attribution.txt": rubi / "docs" / "plaintext-attribution.txt",
        DATA + "dict/JMdict-LICENSE.html": rubi / "docs" / "JMdict-LICENSE.html",
        DATA + "dict/plaintext-dictionaries.json": rubi / "docs" / "plaintext-dictionaries.json",
        DATA + "dict/vndb-attribution.txt": rubi / "docs" / "vndb-attribution.txt",
        DATA + "dict/vndb-names.json": rubi / "docs" / "vndb-names.json",
        DATA + "dict/VNDB-ODbL-1.0.txt": rubi / "third_party" / "licenses" / "VNDB-ODbL-1.0.txt",
        DATA + "dict/VNDB-DbCL-1.0.txt": rubi / "third_party" / "licenses" / "VNDB-DbCL-1.0.txt",
    }
    if hooks:
        files[DATA + "licences/LunaTranslator-GPL-3.0.txt"] = rubi / "third_party" / "LunaTranslator" / "LICENSE"
        files[DATA + "licences/LunaTranslator-README.md"] = rubi / "third_party" / "LunaTranslator" / "README.md"
    return files


def config_text(variant: str, root: Path = ROOT) -> bytes:
    """docs/config.example.ini with [psp] log_level = debug in the debug variant (design §10)."""
    text = (root / "docs" / "config.example.ini").read_text("utf-8")
    pattern = re.compile(r"^log_level = normal\b", re.M)
    if len(pattern.findall(text)) != 1:
        raise ValueError("docs/config.example.ini must have exactly one 'log_level = normal' line")
    if variant == "debug":
        text = pattern.sub("log_level = debug ", text)
    return text.encode("utf-8")


def _prepare_ocr(root: Path):
    path = root / "third_party" / "Rubi_for_vita" / "tools" / "prepare_ocr.py"
    spec = importlib.util.spec_from_file_location("rubi_prepare_ocr", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)  # constants only at import: the submodule's own pins
    return mod


def asset_pins(root: Path = ROOT) -> dict:
    """zip path -> {"bytes", "sha256", "url" or "from"}: the model and its attributions from vita-vn-ocr's releases
    (the submodule's tools/prepare_ocr.py), the dictionaries from Rubi for Vita's release zip with the submodule's
    manifests' pins."""
    ocr = _prepare_ocr(root)
    rubi = root / "third_party" / "Rubi_for_vita"
    release = json.loads((root / "tools" / "release_assets.json").read_text())["rubi_release"]
    plain = json.loads((rubi / "docs" / "plaintext-dictionaries.json").read_text())["key_filter"]
    names = json.loads((rubi / "docs" / "vndb-names.json").read_text())
    url, size, sha = ocr.VOCR6_ASSETS["VOCR6.2_S_w8.vocr"]
    murl, msize, msha = ocr.VOCR_MODEL_ATTRIBUTION_PIN["MODEL-ATTRIBUTION.md"]
    vurl, vsize, vsha = ocr.VOCR6_ATTRIBUTION_PIN["VOCR6-ATTRIBUTION.md"]
    return {
        MODEL: {"bytes": size, "sha256": sha, "url": url},
        MODEL_ATTRIBUTION: {"bytes": msize, "sha256": msha, "url": murl},
        VOCR6_ATTRIBUTION: {"bytes": vsize, "sha256": vsha, "url": vurl},
        DICT: {"bytes": plain["bytes"], "sha256": plain["sha256"],
               "from": f"{release['url']} {release['members']['plaintext.vjdict']}"},
        NAMES: {"bytes": names["bytes"], "sha256": names["sha256"],
                "from": f"{release['url']} {release['members']['vndb-names.vjdict']}"},
    }


def standin_assets() -> dict:
    """zip path -> bytes: small stand-ins with the real names, for the gate's package lane (no download). Each starts
    with STANDIN_MAGIC; the dictionary's is 1,310,728 B, so the debug build's read test has 1 MiB to read."""
    def blob(name: str, size: int) -> bytes:
        head = STANDIN_MAGIC + f" stand-in for {name}: not the real file\n".encode()
        return (head + bytes(range(256)) * (size // 256 + 1))[:size]
    return {
        MODEL: blob("VOCR6.2_S_w8.vocr", 4096),
        MODEL_ATTRIBUTION: STANDIN_MAGIC + b" stand-in: the release zip ships vita-vn-ocr's MODEL-ATTRIBUTION.md here\n",
        VOCR6_ATTRIBUTION: STANDIN_MAGIC + b" stand-in: the release zip ships vita-vn-ocr's VOCR6-ATTRIBUTION.md here\n",
        DICT: blob("plaintext.vjdict", 8 + 256 * 5120),
        NAMES: blob("vndb-names.vjdict", 8192),
    }


def expected_files(variant: str, components=(), fonts=(), font_licences=(), root: Path = ROOT) -> set:
    """Every path a zip of this variant holds, MANIFEST.json and SHA256SUMS included."""
    files = {DATA + "rubi.prx", DATA + "config.ini", PLUGIN_INI_PATH, *ROOT_FILES, *ASSETS}
    files |= set(licence_files(root, hooks="hooks" in components))
    if variant == "debug":
        files.add(DATA + "rubi_probe.prx")
    if "ui" in components:
        files.add(DATA + "rubi_ui.prx")
    if "hooks" in components:
        files.add(DATA + "hooks.bin")
    files |= {DATA + f for f in fonts} | {DATA + "licences/" + f for f in font_licences}
    return files
