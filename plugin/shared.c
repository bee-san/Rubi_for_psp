/* The shared sources the resident module is built from, compiled here so no object lands in core/ or in a
 * submodule. */
#include "../core/ledger.c"
#include "../core/fmt.c"
#include "../core/discid.c"
#include "../core/paths.c"
#include "../core/probe.c"
#include "../core/bootrec.c"
#include "../core/start.c"
#include "../third_party/Rubi_for_vita/core/boot_guard.c"
#ifdef RUBI_DEBUG
/* the memory probe's rules and statistics (plugin/debug/dprobe.c) */
#include "../core/partition.c"
#include "../core/dprobe.c"
#endif
