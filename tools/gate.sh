#!/usr/bin/env bash
# The merge gate (AGENTS.md): every lane on the current checkout. GATE: PASS or GATE: FAIL, one line per lane;
# logs in build/gate/. At most 8 parallel jobs (JOBS).
#   bash tools/gate.sh
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
JOBS=${JOBS:-8}
LOGS=$ROOT/build/gate
rm -rf "$LOGS" && mkdir -p "$LOGS"
declare -a LINES
fail=0
lane() { # lane NAME STATUS DETAIL
  LINES+=("$2 $1${3:+ ($3)}")
  [ "$2" = PASS ] || fail=1
}

# shellcheck source=tools/env.sh
RUBI_ROOT=$ROOT source tools/env.sh 2> "$LOGS/env.log"

# ---- submodules: pinned, never edited here
sub_ok=1
for s in third_party/Rubi_for_vita third_party/vita-vn-ocr; do
  if [ ! -f "$s/.git" ] && [ ! -d "$s/.git" ]; then sub_ok=0; echo "$s: not checked out" >> "$LOGS/submodules.log"; continue; fi
  if [ -n "$(git -C "$s" status --porcelain 2>/dev/null)" ]; then sub_ok=0; git -C "$s" status --porcelain >> "$LOGS/submodules.log"; fi
  pin=$(git rev-parse "HEAD:$s" 2>/dev/null); at=$(git -C "$s" rev-parse HEAD 2>/dev/null)
  if [ -z "$pin" ] || [ "$pin" != "$at" ]; then sub_ok=0; echo "$s: at ${at:-?}, pinned ${pin:-?}" >> "$LOGS/submodules.log"; fi
done
[ $sub_ok = 1 ] && lane submodules PASS "at their pins, clean" || lane submodules FAIL "off their pins, modified or missing: build/gate/submodules.log"

# ---- host: ctest with gcc and clang, ASan/UBSan
host_detail=() ; host_ok=1
if [ -z "$CMAKE" ]; then
  host_ok=0; host_detail+=("no cmake")
else
  for cc in gcc clang; do
    if ! command -v $cc > /dev/null; then host_ok=0; host_detail+=("$cc missing"); continue; fi
    b=build/host-$cc
    rm -rf "$b"
    if "$CMAKE" -S . -B "$b" -G Ninja -DCMAKE_C_COMPILER=$cc -DRUBI_SANITIZE=ON > "$LOGS/host-$cc.log" 2>&1 &&
       "$CMAKE" --build "$b" -j "$JOBS" >> "$LOGS/host-$cc.log" 2>&1 &&
       "$CTEST" --test-dir "$b" -j "$JOBS" --no-tests=error --output-on-failure >> "$LOGS/host-$cc.log" 2>&1; then
      n=$(grep -oE '[0-9]+ tests failed out of [0-9]+' "$LOGS/host-$cc.log" | tail -n1 | awk '{print $6}')
      want=$(( $(ls host/tests/test_*.c | wc -l) + $(ls tools/tests/test_*.py | wc -l) ))
      if [ "${n:-0}" -lt "$want" ]; then host_ok=0; host_detail+=("$cc ran ${n:-0} of $want tests"); continue; fi
      host_detail+=("$cc $(grep -oE '[0-9]+ tests failed out of [0-9]+' "$LOGS/host-$cc.log" | tail -n1 | awk '{print $6-$1"/"$6}')")
    else
      host_ok=0; host_detail+=("$cc failed: build/gate/host-$cc.log")
    fi
  done
fi
[ $host_ok = 1 ] && lane host PASS "${host_detail[*]}" || lane host FAIL "${host_detail[*]}"

# ---- psp: the release and self-test builds of rubi.prx, fakevn, and their gates
psp_ok=1
if [ -z "$PSPDEV" ]; then
  psp_ok=0; psp_why="no pinned pspdev: build/gate/env.log"
else
  for v in release selftest; do
    st=0; [ $v = selftest ] && st=1
    if make -C plugin clean > /dev/null 2>&1 && make -C plugin -j "$JOBS" RUBI_SELFTEST=$st > "$LOGS/psp-$v.log" 2>&1; then
      # the link map's objects are on disk only now: check what the linker used before the next clean
      python3 tools/check_ledger.py --map resident=plugin/rubi.map > "$LOGS/ledger-map-$v.log" 2>&1
      mkdir -p build/psp/$v && cp plugin/rubi.prx plugin/rubi.elf plugin/rubi.map build/psp/$v/ &&
        rm -rf build/psp/$v/su build/psp/$v/obj && mkdir -p build/psp/$v/su build/psp/$v/obj &&
        cp plugin/*.su plugin/*.ci build/psp/$v/su/ && cp plugin/*.o build/psp/$v/obj/
    else
      psp_ok=0; psp_why="build $v failed: build/gate/psp-$v.log"
    fi
  done
  make -C plugin clean > /dev/null 2>&1
  if [ $psp_ok = 1 ]; then
    make -C fakevn -j "$JOBS" > "$LOGS/fakevn.log" 2>&1 || { psp_ok=0; psp_why="fakevn failed: build/gate/fakevn.log"; }
  fi
  if [ $psp_ok = 1 ]; then
    for v in release selftest; do
      python3 tools/check_psp.py --module resident build/psp/$v/rubi.elf --su build/psp/$v/su --src plugin \
        >> "$LOGS/psp-checks.log" 2>&1 || { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
    done
  fi
  [ $psp_ok = 1 ] && psp_why="release $(stat -c %s build/psp/release/rubi.prx) B, selftest $(stat -c %s build/psp/selftest/rubi.prx) B; imports, exports, newlib, frames, chains ok"
fi
[ $psp_ok = 1 ] && lane psp PASS "$psp_why" || lane psp FAIL "$psp_why"

# ---- ledger: the budget table, the allocation sites, the built modules' sizes
mods=()
[ $psp_ok = 1 ] && mods=(--module resident=build/psp/release/rubi.elf --module resident=build/psp/selftest/rubi.elf
                         --objects resident=build/psp/release/obj --objects resident=build/psp/selftest/obj)
maps_ok=1
for v in release selftest; do grep -q '^ledger: PASS' "$LOGS/ledger-map-$v.log" 2>/dev/null || maps_ok=0; done
if python3 tools/check_ledger.py "${mods[@]}" > "$LOGS/ledger.log" 2>&1 && [ $psp_ok = 1 ] && [ $maps_ok = 1 ]; then
  lane ledger PASS "$(grep -cE '^  (kernel|game|extra) ' "$LOGS/ledger.log") pools, item tables named; the resident module's 2 builds within budget; their objects and archive members allocate only in mem.o"
else
  lane ledger FAIL "build/gate/ledger.log$([ $maps_ok = 1 ] || echo ', ledger-map-*.log')$([ $psp_ok = 1 ] || echo '; modules not built')"
fi

# ---- ppsspp: the headless tests against fakevn (emulator behaviour only)
if [ $psp_ok = 1 ] && [ -n "$PPSSPP" ]; then
  pp_ok=1; pp_detail=()
  for v in selftest release; do
    if timeout 900 python3 tests/ppsspp/run.py --ppsspp "$PPSSPP" --prx build/psp/$v/rubi.prx --disc fakevn/disc \
         --build $v > "$LOGS/ppsspp-$v.log" 2>&1; then
      pp_detail+=("$(tail -n1 "$LOGS/ppsspp-$v.log" | sed 's/^ppsspp //')")
    else
      pp_ok=0; pp_detail+=("$v: $(grep -c '^FAIL' "$LOGS/ppsspp-$v.log") failed, build/gate/ppsspp-$v.log")
    fi
  done
  [ $pp_ok = 1 ] && lane ppsspp PASS "${pp_detail[*]}" || lane ppsspp FAIL "${pp_detail[*]}"
else
  lane ppsspp FAIL "$([ -n "$PPSSPP" ] && echo 'PSP build failed' || echo 'no PPSSPPHeadless: build/gate/env.log')"
fi

[ $fail = 0 ] && echo "GATE: PASS" || echo "GATE: FAIL"
printf '%s\n' "${LINES[@]}"
echo "head $(git rev-parse --short HEAD)$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo ' + uncommitted changes')"
exit $fail
