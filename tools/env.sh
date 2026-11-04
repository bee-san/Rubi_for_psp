# Sourced by tools/gate.sh: finds (or fetches) the pinned toolchain and emulator, and cmake.
#   PSPDEV, PATH (pspdev's bin first), PPSSPP (PPSSPPHeadless), CMAKE, CTEST
# Pins: those of third_party/vita-vn-ocr/psp/scripts (pspdev v20261001, PPSSPP 1.20.4 + SDL2 2.32.10).
# Search order: $PSPDEV / $PPSSPP if they hold the pinned release; each directory of RUBI_TOOLS_RO (read-only
# copies, e.g. the fleet box's shared one, which is the default when it exists); RUBI_TOOLS (our cache, default
# ~/.cache/rubi-psp-tools), fetched or built there by the vita-vn-ocr scripts when missing.
RUBI_ROOT=${RUBI_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}
RUBI_TOOLS=${RUBI_TOOLS:-$HOME/.cache/rubi-psp-tools}
_fleet=/local/home/skerraut/herd-vita-ocr/shared/artifacts/psp/tools
[ -n "${RUBI_TOOLS_RO+x}" ] || { [ -d "$_fleet" ] && RUBI_TOOLS_RO=$_fleet || RUBI_TOOLS_RO=; }
_pin_pspdev="v20261001 a86efe624e770005290919617859e9df24bd8fcd3e364f4587f23ec7364b0acd"
_pin_ppsspp="PPSSPP 1.20.4 4de21db3105d9d81a465a8a7e78c68ee3c0e0bf6597d1c1d530f7555f3ad8b31; SDL2 2.32.10 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"
_scripts=$RUBI_ROOT/third_party/vita-vn-ocr/psp/scripts

_pinned() { [ -f "$1/.release" ] && [ "$(cat "$1/.release")" = "$2" ]; }

rubi_find_pspdev() {
  local d
  for d in "${PSPDEV:-}" $(echo "$RUBI_TOOLS_RO" | tr ':' ' ' | sed 's|\([^ ]*\)|\1/pspdev|g') "$RUBI_TOOLS/pspdev"; do
    [ -n "$d" ] && [ -x "$d/bin/psp-gcc" ] && _pinned "$d" "$_pin_pspdev" && { echo "$d"; return 0; }
  done
  return 1
}
rubi_find_ppsspp() {
  local d
  for d in "$(dirname "${PPSSPP:-/nonexistent/x}")" $(echo "$RUBI_TOOLS_RO" | tr ':' ' ' | sed 's|\([^ ]*\)|\1/ppsspp|g') "$RUBI_TOOLS/ppsspp"; do
    [ -n "$d" ] && [ -x "$d/PPSSPPHeadless" ] && _pinned "$d" "$_pin_ppsspp" && { echo "$d/PPSSPPHeadless"; return 0; }
  done
  return 1
}

if ! PSPDEV=$(rubi_find_pspdev); then
  echo "pspdev: fetching the pinned release into $RUBI_TOOLS" >&2
  mkdir -p "$RUBI_TOOLS" && bash "$_scripts/fetch_pspdev.sh" "$RUBI_TOOLS" >&2 && PSPDEV=$(rubi_find_pspdev) ||
    { echo "pspdev: not available" >&2; PSPDEV=; }
fi
if ! PPSSPP=$(rubi_find_ppsspp); then
  echo "PPSSPPHeadless: building the pinned release into $RUBI_TOOLS (once; several minutes)" >&2
  mkdir -p "$RUBI_TOOLS" && OMP_NUM_THREADS=${OMP_NUM_THREADS:-8} bash "$_scripts/build_ppsspp.sh" "$RUBI_TOOLS" >&2 &&
    PPSSPP=$(rubi_find_ppsspp) || { echo "PPSSPPHeadless: not available" >&2; PPSSPP=; }
fi
export PSPDEV PPSSPP
[ -n "$PSPDEV" ] && export PATH="$PSPDEV/bin:$PATH"

CMAKE=$(command -v cmake || true)
[ -n "$CMAKE" ] || CMAKE=$(ls -d "$HOME"/.local/share/mise/installs/cmake/3*/cmake-*/bin/cmake 2>/dev/null | sort -V | tail -n 1)
CTEST=${CMAKE:+$(dirname "$CMAKE")/ctest}
export CMAKE CTEST
