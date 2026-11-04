/* The shared sources the resident module is built from, compiled here so no object lands in core/ or in a
 * submodule. */
#include "../core/ledger.c"
#include "../core/fmt.c"
#include "../core/discid.c"
#include "../core/paths.c"
#include "../core/probe.c"
#include "../core/bootrec.c"
#include "../core/start.c"
#include "../core/freeze.c"
#ifndef RUBI_DEBUG /* the overlay's machinery: not in the debug build (plugin/Makefile) */
#include "../core/input.c"
#include "../core/preflight.c"
#endif
#ifdef RUBI_SELFTEST
#include "../core/selftest.c" /* the self-test script: never in a release build */
#endif
#include "../core/session.c"
#include "../third_party/Rubi_for_vita/core/boot_guard.c"
#ifndef RUBI_DEBUG
#include "../third_party/Rubi_for_vita/kernel/triggers.c"
#endif
#ifdef RUBI_DEBUG
/* the memory probe's rules and statistics (plugin/debug/dprobe.c) */
#include "../core/partition.c"
#include "../core/dprobe.c"
#endif
