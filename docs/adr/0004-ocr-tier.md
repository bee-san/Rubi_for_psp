# 0004: VOCR6.2 Small, w8f, scalar by default; loaded only while the overlay is open

**Context.** vita-vn-ocr's Small model is under 1 MB of int8 weights; Normal (1,189,408 B) and Large (2,475,680 B) are
bigger and slower, and vita-vn-ocr found no PSP recognizer that matched VOCR5-S's accuracy within an estimated 1 s a
box. On PPSSPP, VOCR6.2 Small w8f runs 12.32 ms a CTC frame scalar and 8.37 ms with the VFPU (emulator figures); the
VFPU kernels are bit-exact in PPSSPP but unchecked on a console, whose VFPU flushes denormals.

**Decision.** `VOCR6.2_S_w8.vocr` (819,792 B), w8f mode, tile 4 (118,432 B arena), greedy CTC decoding, scalar kernels
by default; `ocr_vfpu = on` enables the VFPU kernels once a console run's built-in host check passes. The model is
loaded for an OCR job and freed after it. During OCR the clock is raised to 333 MHz where the CFW allows (read back
and logged), the UI thread sleeps 1 ms between lines, and each line is drawn as it is read, with progress on the
status line.

**Consequences.** Recognition takes an estimated 0.97-1.34 s for a median box and 2.15-2.97 s at the 90th percentile,
scalar, plus 0.2-0.8 s for the model's load [estimates]. Rubi for Vita's language model, text spotter and cascade wait
for measured memory and speed (design §17).

**Alternatives.** w8i (slower on the Allegrex: 15.90 ms a frame). Tile 16 (7.47 ms a frame, 235 KiB more arena).
Keeping the model loaded between opens (later, if the extra partition stays free).
