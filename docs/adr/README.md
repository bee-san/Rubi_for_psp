# Decision records

One file per decision: context, decision, consequences, alternatives. A record is changed only by a new
record that supersedes it (and says so at its top). The design that ties them together is
[../design.md](../design.md).

| # | Decision |
|---|---|
| [0001](0001-two-modules.md) | A small resident kernel module in P1, the overlay as a second module in extra RAM only while open |
| [0002](0002-freeze-at-display-call.md) | Stop the game at its next display call; draw on the shown buffer after backing it up |
| [0003](0003-text-capture-order.md) | Text from the hook catalogue first (static buffers, then code hooks), OCR second |
| [0004](0004-ocr-tier.md) | VOCR6.2 Small, w8f, scalar by default; loaded only while the overlay is open |
| [0005](0005-bitmap-font.md) | A compact 1-bit bitmap font file on the Memory Stick, built from pinned free fonts |
| [0006](0006-shared-code.md) | Rubi for Vita and vita-vn-ocr as pinned shallow submodules; never edited here |
| [0007](0007-anki-queue.md) | Rubi for Vita's queue record (version 4) with `platform: psp`; export off the device |
| [0008](0008-hotkey-and-input.md) | L + R with a 50 ms chord window; game input masked while open and until release |
| [0009](0009-local-gate.md) | The merge gate is `tools/gate.sh`; the CI workflow runs the same lanes when Actions run |
| [0010](0010-licence.md) | GPL-3.0-or-later; Rubi for Vita's EUPL-1.2 parts through its compatibility clause |
| [0011](0011-boot-and-session-guard.md) | Rubi's boot guard per game start, plus a session mark around each overlay open |
