# 0007: Rubi for Vita's queue record, version 4, with `platform: psp`; export off the device

**Context.** Rubi for Vita saves cards as JSON records (`<id>.json`, version 4) and JPEGs in an offline queue, and its
app exports them as Lapis notes. Building the package on the device needs SQLite and zip writers and Lapis's note type
(62,800 B of code for Lapis alone on psp-gcc).

**Decision.** The PSP writes the same records with Rubi's own `core/anki_queue.c` and `core/anki.c`, with the facts
written exactly as Rubi's `card_facts` writes them (`"platform": "psp"`, the disc ID, the game, `misc`, `time`), the
screenshot from the frame backup, and `"ocr_engine": "hook"` (no model) or `"vocr"` (the model). Rubi's decoder and
exporter accept these records as they are (they read only `game` among these fields), so no Rubi change is needed for
the records. Export happens off the device: on a Vita with the Rubi app, or with `rubi_export`, Rubi's exporter with a
POSIX platform layer that is a Rubi for Vita pull request, prebuilt for Linux and Windows.

**Consequences.** Cards from both platforms are the same notes, with the same GUIDs and duplicate rules. Until the
POSIX-layer PR lands, a PSP-only user needs a Vita (or builds the tool).

**Alternatives.** An on-device `.apkg` writer (too much code and memory for the overlay). A PSP-only format (two
exporters to maintain). A Python exporter (a second implementation of Rubi's notes).
