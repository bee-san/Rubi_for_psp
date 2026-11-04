#!/usr/bin/env bash
# PPSSPPHeadless 1.20.4, through vita-vn-ocr's script (sha256-checked sources), into RUBI_TOOLS
# (default ~/.cache/rubi-psp-tools). tools/env.sh calls it when no pinned copy is found. Takes several minutes.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=${RUBI_TOOLS:-$HOME/.cache/rubi-psp-tools}
mkdir -p "$DEST"
OMP_NUM_THREADS=${OMP_NUM_THREADS:-8} exec bash "$ROOT/third_party/vita-vn-ocr/psp/scripts/build_ppsspp.sh" "$DEST"
