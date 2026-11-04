# 0007: Rubi for Vita's queue record, version 4, with `platform: psp`

**Context.** Rubi for Vita saves cards as JSON records (`<id>.json`, version 4) and JPEGs in an offline
queue, and its app exports them as Lapis notes. Building the package on the device needs SQLite and zip
writers and Lapis's note type (62,800 B of code for Lapis alone on psp-gcc).

**Decision.** The PSP writes the same records with Rubi's own `core/anki_queue.c`, `"platform": "psp"`, the disc
ID and game name, and `"ocr_engine": "hook"` (no model) or `"vocr"` (the model). Export happens off the
device: copy the folder into a Vita's Rubi queue, or run `tools/rubi_export`, a host build of Rubi's
exporter.

**Consequences.** Cards from both platforms are the same notes, with the same GUIDs and duplicate rules.
Rubi's exporter must accept `"hook"` as an engine (to confirm; else a small Rubi PR).

**Alternatives.** An on-device `.apkg` writer (too much code and memory for the overlay). A PSP-only format
(two exporters to maintain).
