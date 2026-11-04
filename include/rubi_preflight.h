/* The preflight (design §3.4): where the overlay's module and buffers go when the hotkey is pressed, and how much of
 * the overlay fits there. Platform-neutral and host-tested; plugin/overlay.c gives it the firmware's calls.
 *
 * Candidates on a PSP: P9, then P11, then P8, each only if sceKernelQueryMemoryPartitionInfo succeeds with a size above
 * 0 (ARK-4's high-memory mode leaves P9 in place with size 0 [cited: ARK-4 core/compat/psp/high_mem.c:76-95]),
 * attribute 12 and a range outside P2's, compared as physical addresses (sysmem keeps P8-P11's start in the kernel
 * segment and P2's without it [cited: uOFW sysmem.c:646-695]). A partition's free sizes are read only after that check
 * passed: for a missing partition the firmware's free-size calls crash [cited: uOFW partition.c:250-254, :323-326].
 * Under PPSSPP (no query there): P1 only, whose free sizes the emulator answers directly.
 *
 * Tiers, against the largest free block and the partition's reserve, first that fits: full, no OCR, message only, log
 * only. Among the candidates, the best tier wins, then the order P9, P11, P8. */
#ifndef RUBI_PREFLIGHT_H
#define RUBI_PREFLIGHT_H
#include <stdint.h>
#include "rubi_probe.h"

/* The tiers (named RUBI_OPEN_*: RUBI_TIER_NO_OCR and RUBI_TIER_MESSAGE are the budget header's byte counts). */
enum { RUBI_OPEN_FULL = 0, RUBI_OPEN_NO_OCR, RUBI_OPEN_MESSAGE, RUBI_OPEN_LOG_ONLY, RUBI_OPEN_TIERS };

#define RUBI_PREFLIGHT_MAX 3
#define RUBI_ATTR_EXTRA 12u /* the only attribute the module manager accepts for a kernel module's mpidtext [cited: uOFW
                             * sysmem.c:248-320, modulemgr.c:849-861] */

typedef struct {
    int pid;
    int rc;                  /* the query's return code (0 under PPSSPP, which has none) */
    uint32_t start, size, attr;
    int passed;              /* exists, size > 0, attribute 12, outside P2 (PPSSPP: its free size is not an error) */
    const char *why;         /* why it did not pass */
    int32_t total_free;      /* read only for a candidate that passed, else -1 */
    int32_t largest;
    uint32_t reserve;
    int tier;                /* the best tier it fits */
} RubiCandidate;

typedef struct {
    int n;
    RubiCandidate c[RUBI_PREFLIGHT_MAX];
    int chosen;              /* index into c, or -1 */
    int partition;           /* the chosen partition, or -1 */
    int tier;                /* RUBI_OPEN_*: LOG_ONLY when nothing fits */
    uint32_t limit;          /* the bytes the tier allows in the extra pool (the UI module's ledger limit), 0 for LOG_ONLY */
    uint32_t full_need;      /* the full tier's need in the best candidate (for the message), worst case + reserve */
} RubiPreflight;

/* p2_start, p2_size: P2's range from the start's query (ignored under PPSSPP). */
void rubi_preflight(const RubiProbeOps *ops, int ppsspp, uint32_t p2_start, uint32_t p2_size, RubiPreflight *out);
/* The bytes a tier needs before the reserve. */
uint32_t rubi_tier_bytes(int tier);
const char *rubi_tier_name(int tier);
#endif
