# 0010: GPL-3.0-or-later for this repository; GPL-3.0-only for release binaries

**Context.** The owner asked for GPL-3.0-or-later. vita-vn-ocr is GPL-3.0; LunaTranslator's table is GPL-3.0. Rubi for
Vita's `LICENSE` file has been the EUPL-1.2 since bd130a87 (the owner, 2026-10-26), while its `docs/guide.md` still says
GPL-3.0. EUPL-1.2's compatibility clause (Article 5) allows a combined work to be distributed under a licence in its
Appendix, which lists "GPL v. 2, v. 3", not "or later".

**Decision.** This repository's own files are GPL-3.0-or-later. The submodules keep their licences. Release binaries,
which combine code under all three, are distributed under GPL-3.0-only. Every release zip ships the GPL-3.0 and
EUPL-1.2 texts and Rubi's notices (Article 5's attribution right), vita-vn-ocr's model attributions, the fonts'
licences, and the dictionaries' licences (JMdict, the bundle, VNDB's ODbL 1.0 / DbCL 1.0).

**Consequences.** The owner may want to confirm Rubi for Vita's intended licence; nothing here depends on the answer
beyond the release notice.

**Alternatives.** EUPL-1.2 for this repository too (matches Rubi for Vita's file, not the owner's request).
