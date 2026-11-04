# 0004: VOCR6.2 Small, w8f, scalar by default; loaded only while the overlay is open

**Context.** vita-vn-ocr's Small tier is under 1 MB of int8 weights; Normal (1,189,408 B) and Large
(2,475,680 B) are bigger and slower. On PPSSPP, VOCR6.2 Small w8f runs 12.32 ms a CTC frame scalar and 8.37 ms
with the VFPU (emulator figures); the VFPU kernels are bit-exact in PPSSPP but unchecked on a console, whose
VFPU flushes denormals.

**Decision.** `VOCR6.2_S_w8.vocr` (819,792 B), w8f mode, tile 4 (118,432 B arena), scalar kernels by default;
`ocr_vfpu = on` enables the VFPU kernels once a console run's built-in host check passes. The model is
loaded at open and freed at close. The CPU runs at 333 MHz during OCR and is put back afterwards.

**Consequences.** An estimated 0.40-0.55 s a median line scalar (0.25-0.40 s VFPU) and 1.1 MiB at most. Normal
waits for measured free memory (design §17).

**Alternatives.** w8i (slower on the Allegrex: 15.90 ms a frame). Tile 16 (7.47 ms a frame, 235 KiB more
arena). Keeping the model loaded between opens (later, if the extra partition stays free).
