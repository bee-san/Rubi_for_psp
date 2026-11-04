# Changelog

## Unreleased

- The resident module's skeleton: the boot guard (Rubi for Vita's decision, `boot.txt` as a fixed 160 B record
  overwritten in place), the log (renamed to `log.old.txt` past 64 KiB), the memory probe's lines (each existing
  partition's free and largest block at start; never a free-size call for a missing partition), the platform
  (PPSSPP or a PSP), inert starts (no disc ID, L held), the memory ledger and its gate, `fakevn` and the
  PPSSPP-headless tests. Not run on a PSP yet.
