# 0010: GPL-3.0-or-later

**Context.** The owner asked for GPL-3.0-or-later. vita-vn-ocr is GPL-3.0; LunaTranslator's table is GPL-3.0.
Rubi for Vita's `LICENSE` file has been the EUPL-1.2 since bd130a87 (the owner, 2026-10-26), while its
`docs/guide.md` still says GPL-3.0.

**Decision.** This repository's own files are GPL-3.0-or-later. The submodules keep their licences. Releases
combine code under all three; EUPL-1.2's compatibility clause (Article 5 and its Appendix, which lists GPL v3)
allows the combination to be distributed under GPL-3.0, so release binaries are GPL-3.0.

**Consequences.** The owner may want to confirm Rubi for Vita's intended licence; nothing here depends on the
answer beyond the release notice.

**Alternatives.** EUPL-1.2 for this repository too (matches Rubi for Vita's file, not the owner's request).
