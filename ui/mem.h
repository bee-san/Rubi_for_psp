/* The UI module's allocation wrappers (AGENTS.md memory rule 5): the extra pool's ledger, one item per budget row of
 * the pool (include/rubi_ledger_budget.h: RUBI_BUDGET_XB_* the base, _XO_* the OCR job, _XR_* the reading jobs), with
 * the tier's bytes as the pool's limit, so a take past the tier is refused and the caller degrades. Blocks come from
 * the partition the preflight chose, through RubiHost.alloc (plugin/mem.c makes the firmware call); RubiUi's thread is
 * created here, its stack in that partition (stackMpid). Only this file and plugin/mem.c call the allocators. */
#ifndef RUBI_UI_MEM_H
#define RUBI_UI_MEM_H
#include <pspkerneltypes.h>
#include <pspthreadman.h>
#include <stdint.h>
#include "../include/rubi_api.h"
#include "../include/rubi_ledger.h"

enum {
    UI_ITEM_MODULE,      /* the module's own image (counted at its start) */
    UI_ITEM_START_STACK, /* its module_start thread's stack */
    UI_ITEM_STACK,       /* RubiUi's stack */
    UI_ITEM_BACKUP,      /* the frame backup (or the message tier's band, inside this row) */
    UI_ITEM_FONT,
    UI_ITEM_TEXT,
    UI_ITEM_DICT,
    UI_ITEM_MODEL,
    UI_ITEM_ARENA,
    UI_ITEM_CTX,
    UI_ITEM_GREY,
    UI_ITEM_LINES,
    UI_ITEM_READINGS,
    UI_ITEM_ANKI_ARENA,
    UI_ITEM_ANKI_JPEG,
    UI_ITEM_HISTORY,
    UI_ITEMS
};

void rubi_ui_mem_init(RubiHost *host);
/* A block counted under item; NULL when the ledger refuses (item budget, tier limit) or the partition has no room. */
void *rubi_ui_mem_alloc(int item, uint32_t bytes, int *uid);
void rubi_ui_mem_free(int item, int uid, uint32_t bytes);
/* RubiUi (check_psp.py reads the stack from this call). */
SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack);
/* The pool's bytes held now, and those held by buffers (not the image and the stacks). */
uint32_t rubi_ui_mem_held(void);
uint32_t rubi_ui_mem_buffers(void);
uint32_t rubi_ui_mem_refused(void);
#endif
