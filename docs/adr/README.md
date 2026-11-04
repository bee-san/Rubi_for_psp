# Decision records

One file per decision: context, decision, consequences, alternatives. A record is changed only by a new
record that supersedes it (and says so at its top). The design that ties them together is
[../design.md](../design.md).

| # | Decision |
|---|---|
| [0001](0001-two-modules.md) | A small resident kernel module in P1; the overlay as a second module in extra RAM, loaded before the freeze, its buffers taken in phases |
| [0002](0002-freeze-at-display-call.md) | Stop the game at its next display call (thread context only); draw on the shown buffer through the uncached mirror |
| [0003](0003-text-capture-order.md) | Hooks first (static buffers now, code hooks off until a hardware run), OCR second |
| [0004](0004-ocr-tier.md) | VOCR6.2 Small, w8f, scalar by default; loaded only while the overlay is open |
| [0005](0005-bitmap-font.md) | Bitmap fonts in one file indexed by code point (16 px Japanese by default), and a built-in ASCII font |
| [0006](0006-shared-code.md) | Rubi for Vita and vita-vn-ocr as pinned shallow submodules; never edited here |
| [0007](0007-anki-queue.md) | Rubi for Vita's queue record (version 4) with `platform: psp`, accepted as is; export off the device |
| [0008](0008-hotkey-and-input.md) | L + R with Rubi's 300 ms chord window; the game's input hidden by the driver's intercept |
| [0009](0009-local-gate.md) | The merge gate is `tools/gate.sh`; the CI workflow runs the same lanes when Actions run |
| [0010](0010-licence.md) | GPL-3.0-or-later here; release binaries GPL-3.0-only, through EUPL-1.2's compatibility clause |
| [0011](0011-boot-and-session-guard.md) | Rubi's boot guard per game start, `ok` at a clean exit or the first close, a session mark |
| [0012](0012-messages.md) | Every message is the UI module's; the resident module draws nothing |
