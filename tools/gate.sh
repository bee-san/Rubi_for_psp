#!/usr/bin/env bash
# The merge gate (AGENTS.md): every lane on the current checkout. GATE: PASS or GATE: FAIL, one line per lane;
# logs in build/gate/. At most 8 parallel jobs (JOBS).
#   bash tools/gate.sh [--assets]
# --assets: the package lane packages the real pinned model and dictionaries (fetched once into RUBI_ASSETS, about
# 236 MB) instead of its small stand-ins.
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
JOBS=${JOBS:-8}
ASSETS=0
for arg in "$@"; do
  case "$arg" in --assets) ASSETS=1 ;; *) echo "usage: bash tools/gate.sh [--assets]" >&2; exit 2 ;; esac
done
BUILDS="release selftest debug"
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

# ---- psp: the release, self-test and debug builds of rubi.prx and rubi_ui.prx, the debug build's test module, fakevn,
# their gates
psp_ok=1
keep() { # keep NAME DIR STEM [SUBDIR]: a build's PRX, ELF, map, stack files and objects in build/psp/NAME
  local out=build/psp/$1
  mkdir -p "$out" && cp "$2/$3.prx" "$2/$3.elf" "$2/$3.map" "$out/" &&
    rm -rf "$out/su" "$out/obj" && mkdir -p "$out/su" "$out/obj" &&
    cp "$2"/*.su "$2"/*.ci "$out/su/" && cp "$2"/*.o "$out/obj/" &&
    { [ -z "${4:-}" ] || { cp "$2/$4"/*.su "$2/$4"/*.ci "$out/su/" && cp "$2/$4"/*.o "$out/obj/"; }; }
}
if [ -z "$PSPDEV" ]; then
  psp_ok=0; psp_why="no pinned pspdev: build/gate/env.log"
else
  for v in $BUILDS; do
    flags=; [ $v = selftest ] && flags=RUBI_SELFTEST=1; [ $v = debug ] && flags=RUBI_DEBUG=1
    if make -C plugin clean > /dev/null 2>&1 && make -C plugin -j "$JOBS" $flags > "$LOGS/psp-$v.log" 2>&1; then
      # the link map's objects are on disk only now: check what the linker used before the next clean
      python3 tools/check_ledger.py --map resident=plugin/rubi.map > "$LOGS/ledger-map-$v.log" 2>&1
      keep $v plugin rubi "$([ $v = debug ] && echo debug)" || { psp_ok=0; psp_why="keeping build $v failed"; }
    else
      psp_ok=0; psp_why="build $v failed: build/gate/psp-$v.log"
    fi
    # the UI module (design §3.1): the zips take build/psp/ui/<build>/rubi_ui.prx
    if make -C ui clean > /dev/null 2>&1 && make -C ui -j "$JOBS" $flags > "$LOGS/psp-ui-$v.log" 2>&1; then
      python3 tools/check_ledger.py --map ui=ui/rubi_ui.map > "$LOGS/ledger-map-ui-$v.log" 2>&1
      keep ui/$v ui rubi_ui || { psp_ok=0; psp_why="keeping the UI module's build $v failed"; }
    else
      psp_ok=0; psp_why="the UI module's build $v failed: build/gate/psp-ui-$v.log"
    fi
  done
  make -C plugin clean > /dev/null 2>&1
  make -C ui clean > /dev/null 2>&1
  if make -C probe clean > /dev/null 2>&1 && make -C probe -j "$JOBS" > "$LOGS/psp-probe.log" 2>&1; then
    python3 tools/check_ledger.py --map probe=probe/rubi_probe.map > "$LOGS/ledger-map-probe.log" 2>&1
    keep probe probe rubi_probe || { psp_ok=0; psp_why="keeping the test module failed"; }
  else
    psp_ok=0; psp_why="the test module failed: build/gate/psp-probe.log"
  fi
  make -C probe clean > /dev/null 2>&1
  # the dictionary's self-test module (ui/dicttest: the UI module's dictionary objects, ui/dict.mk; never released)
  if make -C ui/dicttest clean > /dev/null 2>&1 && make -C ui/dicttest -j "$JOBS" > "$LOGS/psp-dicttest.log" 2>&1; then
    python3 tools/check_ledger.py --map dicttest=ui/dicttest/rubi_dicttest.map > "$LOGS/ledger-map-dicttest.log" 2>&1
    keep dicttest ui/dicttest rubi_dicttest || { psp_ok=0; psp_why="keeping the dictionary's module failed"; }
  else
    psp_ok=0; psp_why="the dictionary's module failed: build/gate/psp-dicttest.log"
  fi
  make -C ui/dicttest clean > /dev/null 2>&1
  # the overlay's libraries alone, as rubi_ui.prx links them (ui/libcheck: never installed)
  if make -C ui/libcheck clean > /dev/null 2>&1 && make -C ui/libcheck -j "$JOBS" > "$LOGS/psp-uilibs.log" 2>&1; then
    python3 tools/check_ledger.py --map uilibs=ui/libcheck/rubi_ui_libs.map > "$LOGS/ledger-map-uilibs.log" 2>&1
    keep uilibs ui/libcheck rubi_ui_libs || { psp_ok=0; psp_why="keeping the UI libraries' module failed"; }
  else
    psp_ok=0; psp_why="the UI libraries' module failed: build/gate/psp-uilibs.log"
  fi
  make -C ui/libcheck clean > /dev/null 2>&1
  if [ $psp_ok = 1 ]; then
    make -C fakevn -j "$JOBS" > "$LOGS/fakevn.log" 2>&1 || { psp_ok=0; psp_why="fakevn failed: build/gate/fakevn.log"; }
  fi
  if [ $psp_ok = 1 ]; then
    for v in $BUILDS; do
      # the resident module: its threads, and (the debug build has no overlay) its hooks' frames (<= 256 B) and its
      # RubiHost callbacks' chains
      src=(--src plugin --hooks --host); [ $v = debug ] && src=(--src plugin --src plugin/debug)
      python3 tools/check_psp.py --module resident build/psp/$v/rubi.elf --su build/psp/$v/su "${src[@]}" \
        >> "$LOGS/psp-checks.log" 2>&1 || { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
      python3 tools/check_psp.py --module ui build/psp/ui/$v/rubi_ui.elf --su build/psp/ui/$v/su --src ui \
        >> "$LOGS/psp-checks.log" 2>&1 || { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
    done
    python3 tools/check_psp.py --module probe build/psp/probe/rubi_probe.elf --su build/psp/probe/su \
      --entry module_start=RUBI_BUDGET_XP_START_STACK --entry module_stop=RUBI_BUDGET_XP_START_STACK \
      >> "$LOGS/psp-checks.log" 2>&1 || { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
    # the dictionary's code as the UI module links it: its imports, frames and chains in RubiUi's stack
    python3 tools/check_psp.py --module ui build/psp/dicttest/rubi_dicttest.elf --su build/psp/dicttest/su \
      --entry module_start=RUBI_STACK_UI --entry rubi_dict_lookup=RUBI_STACK_UI --entry rubi_readings_step=RUBI_STACK_UI \
      >> "$LOGS/psp-checks.log" 2>&1 || { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
    # the overlay's libraries as the UI module links them: the kernel's libc only, no frame over 4 KiB, the deepest chain
    python3 tools/check_psp.py --module ui build/psp/uilibs/rubi_ui_libs.elf --su build/psp/uilibs/su \
      --entry module_start=RUBI_STACK_UI >> "$LOGS/psp-checks.log" 2>&1 ||
      { psp_ok=0; psp_why="gates failed: build/gate/psp-checks.log"; }
  fi
  size() { stat -c %s "build/psp/$1/$2.prx"; }
  [ $psp_ok = 1 ] && psp_why="rubi.prx release $(size release rubi) B, selftest $(size selftest rubi) B, debug $(size debug rubi) B; rubi_ui.prx release $(size ui/release rubi_ui) B, selftest $(size ui/selftest rubi_ui) B; probe module $(size probe rubi_probe) B, dictionary module $(size dicttest rubi_dicttest) B, UI libraries module $(size uilibs rubi_ui_libs) B; imports, exports, newlib, frames, chains, hook frames ok"
fi
[ $psp_ok = 1 ] && lane psp PASS "$psp_why" || lane psp FAIL "$psp_why"

# ---- ledger: the budget table, the allocation sites, the built modules' sizes
mods=()
if [ $psp_ok = 1 ]; then
  for v in $BUILDS; do
    mods+=(--module resident=build/psp/$v/rubi.elf --objects resident=build/psp/$v/obj)
    mods+=(--module ui=build/psp/ui/$v/rubi_ui.elf --objects ui=build/psp/ui/$v/obj)
  done
  mods+=(--module probe=build/psp/probe/rubi_probe.elf --objects probe=build/psp/probe/obj)
  mods+=(--objects dicttest=build/psp/dicttest/obj --objects uilibs=build/psp/uilibs/obj)
fi
maps_ok=1
for v in $BUILDS probe dicttest uilibs; do grep -q '^ledger: PASS' "$LOGS/ledger-map-$v.log" 2>/dev/null || maps_ok=0; done
for v in $BUILDS; do grep -q '^ledger: PASS' "$LOGS/ledger-map-ui-$v.log" 2>/dev/null || maps_ok=0; done
if python3 tools/check_ledger.py "${mods[@]}" > "$LOGS/ledger.log" 2>&1 && [ $psp_ok = 1 ] && [ $maps_ok = 1 ]; then
  lane ledger PASS "$(grep -cE '^  (kernel|game|extra) ' "$LOGS/ledger.log") pools, item tables named; the resident and UI modules' 3 builds each and the test module within budget; their objects, the dictionary module's, the UI libraries' and their archive members allocate only in mem.o"
else
  lane ledger FAIL "build/gate/ledger.log$([ $maps_ok = 1 ] || echo ', ledger-map-*.log')$([ $psp_ok = 1 ] || echo '; modules not built')"
fi

# ---- ppsspp: the headless tests against fakevn (emulator behaviour only)
if [ $psp_ok = 1 ] && [ -n "$PPSSPP" ]; then
  pp_ok=1; pp_detail=()
  for v in selftest release debug; do
    if timeout 900 python3 tests/ppsspp/run.py --ppsspp "$PPSSPP" --prx build/psp/$v/rubi.prx \
         --ui build/psp/ui/$v/rubi_ui.prx --disc fakevn/disc --build $v --probe-prx build/psp/probe/rubi_probe.prx \
         > "$LOGS/ppsspp-$v.log" 2>&1; then
      pp_detail+=("$(tail -n1 "$LOGS/ppsspp-$v.log" | sed 's/^ppsspp //')")
    else
      pp_ok=0; pp_detail+=("$v: $(grep -c '^FAIL' "$LOGS/ppsspp-$v.log") failed, build/gate/ppsspp-$v.log")
    fi
  done
  # the dictionary on the PSP side (ui/dicttest beside the self-test rubi.prx), against the host's expectations
  if timeout 900 python3 tests/ppsspp/dict.py --ppsspp "$PPSSPP" --prx build/psp/selftest/rubi.prx --disc fakevn/disc \
       --dicttest build/psp/dicttest/rubi_dicttest.prx > "$LOGS/ppsspp-dict.log" 2>&1; then
    pp_detail+=("$(grep '^PASS test_dict_lookups' "$LOGS/ppsspp-dict.log" | sed 's/^PASS test_dict_lookups: //')")
  else
    pp_ok=0; pp_detail+=("dict: failed, build/gate/ppsspp-dict.log")
  fi
  [ $pp_ok = 1 ] && lane ppsspp PASS "${pp_detail[*]}" || lane ppsspp FAIL "${pp_detail[*]}"
else
  lane ppsspp FAIL "$([ -n "$PPSSPP" ] && echo 'PSP build failed' || echo 'no PPSSPPHeadless: build/gate/env.log')"
fi

# ---- package: both release zips from these builds (small stand-in assets unless --assets), tools/e2e_package.py on
# each (files, sizes, checksums, the PRX files the gate built), and each zip extracted into PPSSPP's memory stick as a
# user would and booted with fakevn
if [ $psp_ok = 1 ] && [ -n "$PPSSPP" ]; then
  pk_ok=1; pk_mode=--standin; pk_allow=--allow-standin; pk_what="stand-in assets"
  [ $ASSETS = 1 ] && { pk_mode=--assets; pk_allow=; pk_what="the pinned assets"; }
  rm -rf build/package
  if python3 tools/package.py $pk_mode --prx-dir build/psp --ui-prx-dir build/psp/ui -o build/package \
       > "$LOGS/package.log" 2>&1; then
    normal=$(ls build/package/Rubi-PSP-*.zip | grep -v -- -debug | head -n 1)
    debug=$(ls build/package/Rubi-PSP-*-debug*.zip | head -n 1)
    for z in "$normal" "$debug"; do
      other=$debug; [ "$z" = "$debug" ] && other=$normal
      python3 tools/e2e_package.py "$z" --prx-dir build/psp --ui-prx-dir build/psp/ui $pk_allow --other "$other" \
        >> "$LOGS/package-e2e.log" 2>&1 ||
        pk_ok=0
      timeout 900 python3 tests/ppsspp/run.py --ppsspp "$PPSSPP" --zip "$z" --disc fakevn/disc \
        >> "$LOGS/package-ppsspp.log" 2>&1 || pk_ok=0
    done
    pk_why="$pk_what: $(basename "$normal") $(stat -c %s "$normal") B, $(basename "$debug") $(stat -c %s "$debug") B; e2e $(grep -c ': PASS$' "$LOGS/package-e2e.log")/2, PPSSPP boots $(grep -c '^PASS test_zip_install' "$LOGS/package-ppsspp.log")/2"
  else
    pk_ok=0; pk_why="package.py failed: build/gate/package.log"
  fi
  [ $pk_ok = 1 ] && lane package PASS "$pk_why" || lane package FAIL "$pk_why; build/gate/package-*.log"
else
  lane package FAIL "$([ $psp_ok = 1 ] && echo 'no PPSSPPHeadless: build/gate/env.log' || echo 'PSP build failed')"
fi

[ $fail = 0 ] && echo "GATE: PASS" || echo "GATE: FAIL"
printf '%s\n' "${LINES[@]}"
echo "head $(git rev-parse --short HEAD)$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo ' + uncommitted changes')"
exit $fail
