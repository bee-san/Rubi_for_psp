#!/usr/bin/env bash
# The pinned pspdev toolchain, through vita-vn-ocr's script (sha256-checked), into RUBI_TOOLS
# (default ~/.cache/rubi-psp-tools). tools/env.sh calls it when no pinned copy is found.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST=${RUBI_TOOLS:-$HOME/.cache/rubi-psp-tools}
mkdir -p "$DEST"
exec bash "$ROOT/third_party/vita-vn-ocr/psp/scripts/fetch_pspdev.sh" "$DEST"
