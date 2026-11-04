# 0006: Rubi for Vita and vita-vn-ocr as pinned shallow submodules

**Context.** Rubi for Vita's `core/` has the dictionary lookup, deinflection, sentence readings, the card
record and JPEG encoder, text decoders and filters, the boot decision and the ledger counters, much of it
platform-neutral C. vita-vn-ocr's `runtime/` is dependency-free C99 with a PSP build. Copies would drift.

**Decision.** `third_party/Rubi_for_vita` and `third_party/vita-vn-ocr` are git submodules pinned to commits
on their `main`, cloned shallow. The PSP build compiles the needed files from them; this repository never
edits them. A change the PSP needs goes to that repository as a pull request (under its own merge gate) and
then a submodule bump here. `compat/` holds the few headers their code expects from the Vita SDK.

**Consequences.** One source of truth; bug fixes reach both platforms. A bump is a deliberate PR that runs
the gate. Rubi for Vita's history is large (about 200 MB), hence shallow clones.

**Alternatives.** Vendored copies with a sync script and a checksum manifest (self-contained, but a second
copy). A shared library extracted from Rubi for Vita (a bigger change to that project).
