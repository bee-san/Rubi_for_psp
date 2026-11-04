# Licences of the files in this release

This file ships in every Rubi for PSP release zip as `SEPLUGINS/rubi/licences/README.md` (`tools/package.py` copies it
from `docs/release-licences.md`). The decision behind it is ADR-0010 (`docs/adr/0010-licence.md`).

## The programs

**`rubi.prx`, `rubi_probe.prx` (the -debug zip) and, once it exists, `rubi_ui.prx` are distributed under the GNU
General Public License, version 3 only (GPL-3.0-only): [GPL-3.0.txt](GPL-3.0.txt).** They combine:

| Code | From | Licence |
|---|---|---|
| Rubi for PSP's own code | <https://github.com/bee-san/Rubi_for_psp>, the commit `source_revision` in `MANIFEST.json` | GPL-3.0-or-later |
| Rubi for Vita's code compiled into them (today its boot decision, `core/boot_guard.c`) | <https://github.com/bee-san/Rubi_for_vita>, the commit that Rubi for PSP's `third_party/Rubi_for_vita` submodule pins | EUPL-1.2: [EUPL-1.2.txt](EUPL-1.2.txt) |

The EUPL-1.2 lets a work that combines EUPL code with code under a compatible licence be distributed under that
licence (its Article 5); its Appendix lists the GPL version 3, not "or later", so the combination is GPL-3.0-only.
Rubi for Vita's code is licensed under the EUPL-1.2: [EUPL-1.2.txt](EUPL-1.2.txt) is its repository's `LICENSE`
file, unchanged.

The source of these programs is Rubi for PSP's repository at the commit in `MANIFEST.json`, with its pinned
submodules (`third_party/Rubi_for_vita`, `third_party/vita-vn-ocr`).

## The data files

| File | From | Licence and attribution |
|---|---|---|
| `models/VOCR6.2_S_w8.vocr` | vita-vn-ocr's release v0.4.1-vocr6.2 (<https://github.com/bee-san/vita-vn-ocr>) | [VOCR6-ATTRIBUTION.md](../models/VOCR6-ATTRIBUTION.md) and [MODEL-ATTRIBUTION.md](../models/MODEL-ATTRIBUTION.md), the releases' own attribution files: what the recognizer was trained on and under which licences (among them NVIDIA OCR-Synthetic-Multilingual-v1, CC BY 4.0, and vocabularies ordered by Jiten's lists, CC BY-SA 4.0), and their terms: **use these weights for non-commercial purposes only** |
| `dict/plaintext.vjdict` (Bee's Ultimate Dictionary) | Rubi for Vita's release v0.11.0, the file its `docs/plaintext-dictionaries.json` pins | [plaintext-attribution.txt](../dict/plaintext-attribution.txt): every source keeps its own ownership and licence; JMdict's material under the EDRDG licence (CC BY-SA 4.0), [JMdict-LICENSE.html](../dict/JMdict-LICENSE.html); the frequency ranks from Jiten (CC BY-SA 4.0). Its pins and counts: [plaintext-dictionaries.json](../dict/plaintext-dictionaries.json) |
| `dict/vndb-names.vjdict` (VNDB Names, PSP & PS Vita) | Rubi for Vita's release v0.11.0, the file its `docs/vndb-names.json` pins | [vndb-attribution.txt](../dict/vndb-attribution.txt): VNDB contributors; the database under the Open Database License 1.0, its contents under the Database Contents License 1.0: [VNDB-ODbL-1.0.txt](../dict/VNDB-ODbL-1.0.txt), [VNDB-DbCL-1.0.txt](../dict/VNDB-DbCL-1.0.txt). Its pins: [vndb-names.json](../dict/vndb-names.json) |

Files that later releases add carry their licences here too: `hooks.bin`, built from LunaTranslator's PSP hook table
(GPL-3.0; `LunaTranslator-GPL-3.0.txt` and `LunaTranslator-README.md` in this folder), and the overlay's fonts (their
licence files in this folder).
