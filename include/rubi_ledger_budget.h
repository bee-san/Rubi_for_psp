/* The memory ledger's budget table: one #define per item (its worst case in bytes), per pool (its limit) and per
 * phase sum, with the source of each number. docs/design.md §3.3 explains every row; tools/check_ledger.py reads this
 * file with the same integer arithmetic the C code uses, fails the gate when a pool's worst case exceeds its limit, a
 * RUBI_CHECK_* value is negative, or a built module needs more than its declared size, and prints the table. Raising a
 * number is a deliberate act the pull request must justify (AGENTS.md, memory rule 5).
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
/* rubi.prx's load peak: the larger of its file and its text + data + bss, rounded to 256 B. The skeleton needs
 * 16,384 B [measured: build/psp/release, page-rounded _end]; the budget is the design's [estimate] for the whole
 * resident module (about 28 KiB of code plus the rings). */
#define RUBI_BUDGET_RESIDENT_MODULE (48u * RUBI_KIB)
#define RUBI_STACK_RESIDENT (8u * RUBI_KIB)           /* RubiMain: file and module calls run on it [cited: review F9] */
#define RUBI_BUDGET_RESIDENT_STACK RUBI_STACK_RESIDENT
#define RUBI_STACK_MODULE_START (8u * RUBI_KIB)       /* module_start's thread, declared (module_start_thread_parameter) */
#define RUBI_BUDGET_MODULE_START_STACK RUBI_STACK_MODULE_START
#define RUBI_BUDGET_LOAD_TMP 512u                     /* SceModmgrLMTmp, per load [cited: uOFW modulemgr.c:423] */
#define RUBI_BUDGET_FIRMWARE_OBJECTS (4u * RUBI_KIB)  /* UIDs, the module, threads, files for us [estimate] */
#define RUBI_WORST_KERNEL (RUBI_BUDGET_RESIDENT_MODULE + RUBI_BUDGET_RESIDENT_STACK + RUBI_BUDGET_MODULE_START_STACK + \
                           RUBI_BUDGET_LOAD_TMP + RUBI_BUDGET_FIRMWARE_OBJECTS)
#define RUBI_LIMIT_KERNEL (80u * RUBI_KIB)            /* a deliberate cap (design §3.3) */

/* ---- Pool "game": the game's user partition (P2), code-hook titles only, from game start to exit. */
#define RUBI_HOOK_SITES_MAX 6u                        /* Luna's most sites a title [cited: Rubi core/hook_luna_psp.inc] */
#define RUBI_HOOK_TRAMPOLINE 128u
#define RUBI_HOOK_SLOT 528u                           /* 16 B header + 512 B of text */
#define RUBI_HOOK_HEADER 64u
#define RUBI_BUDGET_HOOK_BLOCK RUBI_PAGE              /* 6 x (128 + 528) + 64 = 4,000 B, one page */
#define RUBI_WORST_GAME RUBI_BUDGET_HOOK_BLOCK
#define RUBI_LIMIT_GAME RUBI_PAGE

/* ---- Pool "extra": P9, else P11, else P8 (P1 under PPSSPP), from the hotkey until just after the game resumes.
 * Phases: the base for the whole open, then an OCR job or the reading jobs, never both (design §3.3). */
#define RUBI_SCREEN_W 480u
#define RUBI_SCREEN_H 272u
#define RUBI_BUDGET_UI_MODULE (320u * RUBI_KIB)       /* rubi_ui.prx's load peak [estimate from measured objects] */
#define RUBI_BUDGET_UI_START_STACK (4u * RUBI_KIB)    /* its module_start thread [cited: uOFW modulemgr.c:1725] */
#define RUBI_STACK_UI (32u * RUBI_KIB)                /* RubiUi [estimate]; VOCR used 3,080 B [measured: PPSSPP] */
#define RUBI_BUDGET_UI_STACK RUBI_STACK_UI
#define RUBI_BUDGET_FRAME_BACKUP (RUBI_SCREEN_W * RUBI_SCREEN_H * 4u)    /* 8888; 522,240 B */
#define RUBI_BUDGET_FONT (320u * RUBI_KIB)            /* rubi.rfnt: 16 px CP932 set + index + 12/8 px sets [estimate] */
#define RUBI_BUDGET_TEXT (32u * RUBI_KIB)             /* the page, its readings, layout spans [estimate] */
#define RUBI_BUDGET_DICT_ARENA (64u * RUBI_KIB)       /* Rubi's lookup arena [cited: docs/local-dictionaries.md] */
#define RUBI_WORST_EXTRA_BASE (RUBI_BUDGET_UI_MODULE + RUBI_BUDGET_UI_START_STACK + RUBI_BUDGET_UI_STACK + \
                               RUBI_BUDGET_FRAME_BACKUP + RUBI_BUDGET_FONT + RUBI_BUDGET_TEXT + RUBI_BUDGET_DICT_ARENA)
/* the OCR job */
#define RUBI_BUDGET_OCR_MODEL 819792u                 /* VOCR6.2_S_w8.vocr [measured: file] */
#define RUBI_BUDGET_OCR_ARENA 118432u                 /* w8f tile 4, up to 1,024 px [measured: PPSSPP profile] */
#define RUBI_BUDGET_OCR_CTX 3920u                     /* vocr_model + vocr_ctx [measured: PPSSPP profile] */
#define RUBI_BUDGET_OCR_GREY (RUBI_SCREEN_W * RUBI_SCREEN_H)            /* 130,560 B */
#define RUBI_BUDGET_OCR_LINES 25355u                  /* vocr_lines, whole screen [cited: vita-vn-ocr psp/README.md] */
#define RUBI_WORST_EXTRA_OCR (RUBI_BUDGET_OCR_MODEL + RUBI_BUDGET_OCR_ARENA + RUBI_BUDGET_OCR_CTX + \
                              RUBI_BUDGET_OCR_GREY + RUBI_BUDGET_OCR_LINES)
/* the reading jobs (may overlap one another) */
#define RUBI_BUDGET_READINGS 196608u                  /* VJO_READINGS_SCRATCH [cited: Rubi core/sentence_reading.h:44] */
#define RUBI_BUDGET_ANKI_ARENA 90112u                 /* Rubi's card arena [cited: Rubi docs/memory-ledger.md] */
#define RUBI_BUDGET_ANKI_JPEG (128u * RUBI_KIB)       /* a 480 x 272 baseline JPEG and encoder state [estimate] */
#define RUBI_BUDGET_HISTORY (40u * RUBI_KIB)          /* a visit's 16 KiB + 24 KiB of history.csv [cited: Rubi docs] */
#define RUBI_WORST_EXTRA_READ (RUBI_BUDGET_READINGS + RUBI_BUDGET_ANKI_ARENA + RUBI_BUDGET_ANKI_JPEG + \
                               RUBI_BUDGET_HISTORY)
/* The pool's worst case is the base plus the larger job set, which is the OCR job (checked below). */
#define RUBI_CHECK_OCR_IS_LARGEST_JOB (RUBI_WORST_EXTRA_OCR - RUBI_WORST_EXTRA_READ)
#define RUBI_WORST_EXTRA (RUBI_WORST_EXTRA_BASE + RUBI_WORST_EXTRA_OCR)
#define RUBI_LIMIT_EXTRA (2560u * RUBI_KIB)           /* 2,621,440 B: 210,613 B over the worst case */
/* The preflight's tiers (design §3.4), before the reserve. */
#define RUBI_TIER_NO_OCR (RUBI_WORST_EXTRA_BASE + RUBI_WORST_EXTRA_READ)
#define RUBI_TIER_MESSAGE (RUBI_BUDGET_UI_MODULE + RUBI_BUDGET_UI_START_STACK + RUBI_BUDGET_UI_STACK)
/* The reserve left free beside us, per partition [estimates; revised after design §17]. */
#define RUBI_RESERVE_P9 (1024u * RUBI_KIB)
#define RUBI_RESERVE_P11 (512u * RUBI_KIB)
#define RUBI_RESERVE_P8 (512u * RUBI_KIB)
#define RUBI_RESERVE_PPSSPP_P1 (256u * RUBI_KIB)

/* Declared sizes of the built modules (load peaks); check_ledger.py --module checks them. */
#define RUBI_MODULE_RESIDENT_DECLARED RUBI_BUDGET_RESIDENT_MODULE
#define RUBI_MODULE_UI_DECLARED RUBI_BUDGET_UI_MODULE

#endif
