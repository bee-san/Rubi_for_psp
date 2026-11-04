/* The memory ledger's budget table (docs/design.md §3.3). tools/check_ledger.py reads this file with the same integer
 * arithmetic the C code uses.
 *
 * Naming rule (the checker derives each pool's worst case from it and fails when RUBI_WORST_<POOL> differs):
 *   RUBI_BUDGET_K_*   pool "kernel" (P1); worst case = their sum
 *   RUBI_BUDGET_G_*   pool "game" (P2);   worst case = their sum
 *   RUBI_BUDGET_XB_*  pool "extra", the base held for the whole open
 *   RUBI_BUDGET_XO_*  pool "extra", the OCR job
 *   RUBI_BUDGET_XR_*  pool "extra", the reading jobs (readings, a card, earlier lines; they may overlap each other)
 *   RUBI_BUDGET_XP_*  pool "extra", the debug build's memory probe (RubiMain's and module_start's steps, never during
 *                     an open: RubiMain runs the probe's steps and the opens one at a time)
 *                     extra's worst case = max(sum(XB) + max(sum(XO), sum(XR)), sum(XP)): the two job sets never
 *                     overlap, and the probe never overlaps an open
 * Every item in a wrapper's table (plugin/mem.c, ui/mem.c) names one RUBI_BUDGET_<P>_* of its pool.
 * The checker also fails when a pool's worst case exceeds RUBI_LIMIT_<POOL>, a RUBI_CHECK_* value is negative, or a
 * built module needs more than its declared size. Raising a number is a deliberate act the pull request must justify
 * (AGENTS.md, memory rule 5).
 *
 * Only plain unsigned integer arithmetic (+ - * / and parentheses) and other RUBI_ names: no casts, no sizeof.
 * RUBI_CHECK_* values are evaluated by the checker only (they may be negative there; C must never use them). */
#ifndef RUBI_LEDGER_BUDGET_H
#define RUBI_LEDGER_BUDGET_H

#define RUBI_PAGE 4096u
#define RUBI_KIB 1024u

/* ---- Pool "kernel": the kernel partition (P1, 3 MiB in game mode [cited: uOFW sysmem.c:625]), from game start to
 * exit, shared with the firmware and every other plugin. */
#define RUBI_TEXT_RING (8u * RUBI_KIB)                /* in the module's bss: the latest raw hooked lines [estimate] */
#define RUBI_LOG_RING (2u * RUBI_KIB)                 /* in the module's bss: appended at start and while frozen */
/* rubi.prx's load peak: the larger of its file and its text + data + bss, rounded to 256 B, with both rings in its
 * bss. The skeleton needed 16,640 B (release) and 16,896 B (self-test); with the display part the builds need
 * 45,568 B (release) and 49,152 B (self-test), the debug build (no overlay) 40,192 B [measured: check_ledger.py on
 * the gate's builds]. The file sets the peak: its relocations (.rel.text) are 9,488 B of the release build's file
 * [measured: psp-readelf], which the design's 48 KiB [estimate] (about 28 KiB of code, the rings, the bss of design
 * §3.3) did not count. 52 KiB [chosen]: the self-test build's measured peak and 4 KiB, within the pool's limit; the
 * hooks part's ring and code will need the pool's limit looked at again (docs/display.md). */
#define RUBI_BUDGET_K_MODULE (52u * RUBI_KIB)
#define RUBI_STACK_RESIDENT (8u * RUBI_KIB)           /* RubiMain: file and module calls run on it [cited: review F9] */
#define RUBI_BUDGET_K_MAIN_STACK RUBI_STACK_RESIDENT
#define RUBI_STACK_MODULE_START (8u * RUBI_KIB)       /* module_start's thread, declared (module_start_thread_parameter) */
#define RUBI_BUDGET_K_START_STACK RUBI_STACK_MODULE_START
#define RUBI_BUDGET_K_LOAD_TMP 512u                   /* SceModmgrLMTmp, per load [cited: uOFW modulemgr.c:423] */
#define RUBI_BUDGET_K_FIRMWARE (4u * RUBI_KIB)        /* UIDs, the module, threads, files for us [estimate] */
#define RUBI_WORST_KERNEL (RUBI_BUDGET_K_MODULE + RUBI_BUDGET_K_MAIN_STACK + RUBI_BUDGET_K_START_STACK + \
                           RUBI_BUDGET_K_LOAD_TMP + RUBI_BUDGET_K_FIRMWARE)
#define RUBI_LIMIT_KERNEL (80u * RUBI_KIB)            /* a deliberate cap [chosen: design §3.3] */

/* ---- Pool "game": the game's user partition (P2), code-hook titles only, from game start to exit. */
#define RUBI_HOOK_SITES_MAX 6u                        /* Luna's most sites a title [cited: Rubi core/hook_luna_psp.inc] */
#define RUBI_HOOK_TRAMPOLINE 128u
#define RUBI_HOOK_SLOT 528u                           /* 16 B header + 512 B of text */
#define RUBI_HOOK_HEADER 64u
#define RUBI_BUDGET_G_HOOK_BLOCK RUBI_PAGE            /* 6 x (128 + 528) + 64 = 4,000 B, one page */
#define RUBI_WORST_GAME RUBI_BUDGET_G_HOOK_BLOCK
#define RUBI_LIMIT_GAME RUBI_PAGE
#define RUBI_CHECK_HOOK_BLOCK_FITS (RUBI_BUDGET_G_HOOK_BLOCK - RUBI_HOOK_SITES_MAX * (RUBI_HOOK_TRAMPOLINE + \
                                    RUBI_HOOK_SLOT) - RUBI_HOOK_HEADER)

/* ---- Pool "extra": P9, else P11, else P8 (P1 under PPSSPP), from the hotkey until just after the game resumes. */
#define RUBI_SCREEN_W 480u
#define RUBI_SCREEN_H 272u
/* the base */
#define RUBI_BUDGET_XB_UI_MODULE (320u * RUBI_KIB)    /* rubi_ui.prx's load peak [estimate from measured objects] */
#define RUBI_BUDGET_XB_UI_START_STACK (4u * RUBI_KIB) /* its module_start thread [cited: uOFW modulemgr.c:1725] */
#define RUBI_STACK_UI (32u * RUBI_KIB)                /* RubiUi [estimate]; VOCR used 3,080 B [measured: PPSSPP] */
#define RUBI_BUDGET_XB_UI_STACK RUBI_STACK_UI
#define RUBI_BUDGET_XB_FRAME_BACKUP (RUBI_SCREEN_W * RUBI_SCREEN_H * 4u)   /* 8888; 522,240 B */
#define RUBI_BUDGET_XB_FONT (320u * RUBI_KIB)         /* rubi.rfnt: 16 px CP932 set + index + 12/8 px sets [estimate] */
#define RUBI_BUDGET_XB_TEXT (32u * RUBI_KIB)          /* the page, its readings, layout spans [estimate] */
/* Rubi's lookup arena with its session [cited: Rubi docs/local-dictionaries.md, shell/worker.c mem_alloc]: on the PSP the
 * session 6,784 B and the largest lookup 55,838 B (core/local_dict.c SessionLookupFits) [measured: psp-gcc sizeof],
 * 38,680 B at most on Rubi's 56 lookup cases with both dictionaries [measured: PPSSPP, docs/dictionary.md] */
#define RUBI_BUDGET_XB_DICT_ARENA (64u * RUBI_KIB)
#define RUBI_WORST_EXTRA_BASE (RUBI_BUDGET_XB_UI_MODULE + RUBI_BUDGET_XB_UI_START_STACK + RUBI_BUDGET_XB_UI_STACK + \
                               RUBI_BUDGET_XB_FRAME_BACKUP + RUBI_BUDGET_XB_FONT + RUBI_BUDGET_XB_TEXT + \
                               RUBI_BUDGET_XB_DICT_ARENA)
/* the OCR job */
#define RUBI_BUDGET_XO_MODEL 819792u                  /* VOCR6.2_S_w8.vocr [measured: file] */
#define RUBI_BUDGET_XO_ARENA 118432u                  /* w8f tile 4, up to 1,024 px [measured: PPSSPP profile] */
#define RUBI_BUDGET_XO_CTX 3920u                      /* vocr_model + vocr_ctx [measured: PPSSPP profile] */
#define RUBI_BUDGET_XO_GREY (RUBI_SCREEN_W * RUBI_SCREEN_H)                /* 130,560 B */
#define RUBI_BUDGET_XO_LINES 25355u                   /* vocr_lines, whole screen [cited: vita-vn-ocr psp/README.md] */
#define RUBI_WORST_EXTRA_OCR (RUBI_BUDGET_XO_MODEL + RUBI_BUDGET_XO_ARENA + RUBI_BUDGET_XO_CTX + \
                              RUBI_BUDGET_XO_GREY + RUBI_BUDGET_XO_LINES)
/* the reading jobs */
/* VJO_READINGS_SCRATCH [cited: Rubi core/sentence_reading.h:44]; 93,712 B at most over Rubi's 3,000 test lines in
 * pages [measured: host], 92,936 B over 20 pages [measured: PPSSPP] (docs/dictionary.md) */
#define RUBI_BUDGET_XR_READINGS 196608u
#define RUBI_BUDGET_XR_ANKI_ARENA 90112u              /* Rubi's card arena [cited: Rubi docs/memory-ledger.md] */
#define RUBI_BUDGET_XR_ANKI_JPEG (128u * RUBI_KIB)    /* a 480 x 272 baseline JPEG and encoder state [estimate] */
#define RUBI_BUDGET_XR_HISTORY (40u * RUBI_KIB)       /* a visit's 16 KiB + 24 KiB of history.csv [cited: Rubi docs] */
#define RUBI_WORST_EXTRA_READ (RUBI_BUDGET_XR_READINGS + RUBI_BUDGET_XR_ANKI_ARENA + RUBI_BUDGET_XR_ANKI_JPEG + \
                               RUBI_BUDGET_XR_HISTORY)
/* The worst case is the base plus the larger job set, the OCR job (the checker derives and compares it). */
#define RUBI_CHECK_OCR_IS_LARGEST_JOB (RUBI_WORST_EXTRA_OCR - RUBI_WORST_EXTRA_READ)
#define RUBI_WORST_EXTRA (RUBI_WORST_EXTRA_BASE + RUBI_WORST_EXTRA_OCR)
#define RUBI_LIMIT_EXTRA (2560u * RUBI_KIB)           /* [chosen]: the worst case rounded up to 2,560 KiB (+210,613 B) */
/* The preflight's tiers (design §3.4), before the reserve. */
#define RUBI_TIER_NO_OCR (RUBI_WORST_EXTRA_BASE + RUBI_WORST_EXTRA_READ)
#define RUBI_TIER_MESSAGE (RUBI_BUDGET_XB_UI_MODULE + RUBI_BUDGET_XB_UI_START_STACK + RUBI_BUDGET_XB_UI_STACK)
/* The message-only tier also takes a 32 KiB band buffer (16 rows at 8888 are 30,720 B [computed: design §12]). It is
 * taken under the frame backup's row, which that tier does not use, so it adds nothing to the pool's worst case. */
#define RUBI_MESSAGE_BAND (32u * RUBI_KIB)
#define RUBI_TIER_MESSAGE_ONLY (RUBI_TIER_MESSAGE + RUBI_MESSAGE_BAND)
#define RUBI_CHECK_BAND_IN_BACKUP (RUBI_BUDGET_XB_FRAME_BACKUP - RUBI_MESSAGE_BAND)
/* The reserve left free beside us, per partition [estimates; revised after design §17]. */
#define RUBI_RESERVE_P9 (1024u * RUBI_KIB)
#define RUBI_RESERVE_P11 (512u * RUBI_KIB)
#define RUBI_RESERVE_P8 (512u * RUBI_KIB)
#define RUBI_RESERVE_PPSSPP_P1 (256u * RUBI_KIB)

/* The debug build's memory probe (design §17 items 1-3 and 9; docs/test-requests/release-probe.md), debug builds only:
 * one step at a time, at game start (module_start) and 10 s in (RubiMain), each freed before the next. */
#define RUBI_BUDGET_XP_MODULE (320u * RUBI_KIB)       /* rubi_probe.prx: the UI module's load peak, mostly bss [chosen] */
#define RUBI_BUDGET_XP_START_STACK (4u * RUBI_KIB)    /* its start and stop threads: 4 KiB, declared in probe/exports.exp */
#define RUBI_STACK_PROBE_THREAD RUBI_STACK_UI         /* a thread with RubiUi's stack, created with stackMpid */
#define RUBI_BUDGET_XP_THREAD_STACK RUBI_STACK_PROBE_THREAD
#define RUBI_BUDGET_XP_READ_BUF (64u * RUBI_KIB)      /* the dictionary read test's buffer: one 64 KiB read */
#define RUBI_PROBE_FB_STRIDE 512u                     /* pixels a row, as games use [cited: design §2] */
#define RUBI_BUDGET_XP_FRAME (RUBI_PROBE_FB_STRIDE * RUBI_SCREEN_H * 2u) /* the frame test's 565 framebuffer: 278,528 B */
#define RUBI_WORST_EXTRA_PROBE (RUBI_BUDGET_XP_MODULE + RUBI_BUDGET_XP_START_STACK + RUBI_BUDGET_XP_THREAD_STACK + \
                                RUBI_BUDGET_XP_READ_BUF + RUBI_BUDGET_XP_FRAME)
/* The probe needs less than an open, so it never sets the pool's worst case (RUBI_WORST_EXTRA). */
#define RUBI_CHECK_PROBE_WITHIN_OPEN (RUBI_WORST_EXTRA - RUBI_WORST_EXTRA_PROBE)

/* Declared sizes of the built modules (load peaks); check_ledger.py --module checks them. */
#define RUBI_MODULE_RESIDENT_DECLARED RUBI_BUDGET_K_MODULE
#define RUBI_MODULE_UI_DECLARED RUBI_BUDGET_XB_UI_MODULE
#define RUBI_MODULE_PROBE_DECLARED RUBI_BUDGET_XP_MODULE

#endif
