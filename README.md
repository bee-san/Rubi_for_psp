# Rubi for PSP

[![Discord](https://img.shields.io/discord/754001738184392704?logo=discord&label=Discord)](https://characterdictionary.tokyo/discord)

Rubi for PSP reads a PSP game's Japanese text and shows a reading overlay on top of the game: the text with
furigana, the dictionary entry of the word under the cursor, d-pad and analog navigation, and one button to
save an Anki card. It is the PSP sibling of [Rubi for Vita](https://github.com/bee-san/Rubi_for_vita) and
uses the same dictionaries and the same card queue.

**Status: in development.** What has been tested, and where, is in
[docs/hardware-results.md](docs/hardware-results.md). The design is in [docs/design.md](docs/design.md), its
decisions in [docs/adr/](docs/adr/).

## What it needs

- A PSP-2000, PSP-3000 or PSP Go (64 MB of RAM) with custom firmware that loads plugins: ARK-4, PRO-C or
  ME/LME. The PSP-1000 is not supported.
- A Memory Stick with room for the dictionary (about 160 MB).

## How it works, briefly

- A small plugin stays loaded while you play. It captures the game's text from the game's memory for the
  titles in its hook catalogue, and does almost nothing else.
- Press **L + R**: the game pauses at the end of its current frame and the overlay opens. Its code, font and
  dictionary buffers are loaded into the PSP's extra RAM only while it is open, and freed when it closes.
- Games without a hook are read with on-device OCR ([vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr)).
- Cards go to the same offline queue format as Rubi for Vita, and are exported as Anki notes off the PSP
  (with the Rubi app on a Vita, or on a PC).

## Building

See [AGENTS.md](AGENTS.md) for the merge gate and [docs/design.md](docs/design.md) §14 for the build and the
tests (host tests, the PSP build with pspdev, and PPSSPP-headless runs).

## Licence

GPL-3.0-or-later ([LICENSE](LICENSE)). Release builds also contain code from Rubi for Vita (EUPL-1.2) and
vita-vn-ocr (GPL-3.0); see [docs/adr/0010-licence.md](docs/adr/0010-licence.md).
