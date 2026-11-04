/* The UI module's allocation wrappers (see mem.h). */
#include <pspkernel.h>
#include <pspintrman.h>
#include <pspthreadman.h>
#include "mem.h"
#include "../include/rubi_ledger_budget.h"

extern char __executable_start[], _end[];

/* One item per budget row of the extra pool; check_ledger.py checks the names against the header's rows. */
static const RubiLedgerItem items[UI_ITEMS] = {
    [UI_ITEM_MODULE] = {"rubi_ui.prx", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_UI_MODULE},
    [UI_ITEM_START_STACK] = {"UI start stack", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_UI_START_STACK},
    [UI_ITEM_STACK] = {"RubiUi stack", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_UI_STACK},
    [UI_ITEM_BACKUP] = {"frame backup", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_FRAME_BACKUP},
    [UI_ITEM_FONT] = {"fonts", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_FONT},
    [UI_ITEM_TEXT] = {"text and layout", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_TEXT},
    [UI_ITEM_DICT] = {"dictionary arena", RUBI_POOL_EXTRA, RUBI_BUDGET_XB_DICT_ARENA},
    [UI_ITEM_MODEL] = {"OCR model", RUBI_POOL_EXTRA, RUBI_BUDGET_XO_MODEL},
    [UI_ITEM_ARENA] = {"OCR arena", RUBI_POOL_EXTRA, RUBI_BUDGET_XO_ARENA},
    [UI_ITEM_CTX] = {"OCR contexts", RUBI_POOL_EXTRA, RUBI_BUDGET_XO_CTX},
    [UI_ITEM_GREY] = {"OCR grey crop", RUBI_POOL_EXTRA, RUBI_BUDGET_XO_GREY},
    [UI_ITEM_LINES] = {"OCR line finder", RUBI_POOL_EXTRA, RUBI_BUDGET_XO_LINES},
    [UI_ITEM_READINGS] = {"readings scratch", RUBI_POOL_EXTRA, RUBI_BUDGET_XR_READINGS},
    [UI_ITEM_ANKI_ARENA] = {"card arena", RUBI_POOL_EXTRA, RUBI_BUDGET_XR_ANKI_ARENA},
    [UI_ITEM_ANKI_JPEG] = {"card JPEG", RUBI_POOL_EXTRA, RUBI_BUDGET_XR_ANKI_JPEG},
    [UI_ITEM_HISTORY] = {"earlier lines", RUBI_POOL_EXTRA, RUBI_BUDGET_XR_HISTORY},
};

static RubiLedger ledger;
static RubiHost *host;

static int take(int item, uint32_t bytes)
{
    unsigned int s = sceKernelCpuSuspendIntr();
    int rc = rubi_ledger_take(&ledger, item, bytes);
    sceKernelCpuResumeIntr(s);
    return rc;
}

static void give(int item, uint32_t bytes)
{
    unsigned int s = sceKernelCpuSuspendIntr();
    rubi_ledger_give(&ledger, item, bytes);
    sceKernelCpuResumeIntr(s);
}

void rubi_ui_mem_init(RubiHost *h)
{
    host = h;
    rubi_ledger_init(&ledger, items, UI_ITEMS);
    /* the tier's bytes (design §3.4): a take past them is refused even within its item's budget */
    rubi_ledger_set_limit(&ledger, RUBI_POOL_EXTRA, h->limit < RUBI_LIMIT_EXTRA ? h->limit : RUBI_LIMIT_EXTRA);
    take(UI_ITEM_MODULE, rubi_alloc_rounded((uint32_t)(_end - __executable_start)));
    take(UI_ITEM_START_STACK, RUBI_BUDGET_XB_UI_START_STACK);
}

void *rubi_ui_mem_alloc(int item, uint32_t bytes, int *uid)
{
    uint32_t counted = rubi_alloc_rounded(bytes);
    void *p;
    *uid = -1;
    if (take(item, counted) != RUBI_LEDGER_OK)
        return NULL;
    p = host->alloc(items[item].name, bytes, uid);
    if (!p)
        give(item, counted);
    return p;
}

void rubi_ui_mem_free(int item, int uid, uint32_t bytes)
{
    if (uid < 0)
        return;
    host->free(uid);
    give(item, rubi_alloc_rounded(bytes));
}

SceUID rubi_thread_create(int item, const char *name, SceKernelThreadEntry entry, int prio, int stack)
{
    SceKernelThreadOptParam opt;
    SceUID th;
    uint32_t counted = rubi_alloc_rounded((uint32_t)stack);
    int rc = take(item, counted);
    if (rc != RUBI_LEDGER_OK)
        return rc;
    opt.size = sizeof(opt);
    opt.stackMpid = host->partition; /* the stack in the extra partition too (PPSSPP ignores it [measured: ldprobe]) */
    th = sceKernelCreateThread(name, entry, prio, stack, 0, &opt);
    if (th < 0)
        give(item, counted);
    /* RubiUi ends with sceKernelExitDeleteThread; its stack stays counted in this module's ledger, which goes with
     * the module at the unload */
    return th;
}

uint32_t rubi_ui_mem_held(void) { return rubi_ledger_pool_current(&ledger, RUBI_POOL_EXTRA); }

uint32_t rubi_ui_mem_buffers(void)
{
    return rubi_ui_mem_held() - rubi_ledger_current(&ledger, UI_ITEM_MODULE) -
           rubi_ledger_current(&ledger, UI_ITEM_START_STACK) - rubi_ledger_current(&ledger, UI_ITEM_STACK);
}

uint32_t rubi_ui_mem_refused(void) { return ledger.refused; }
