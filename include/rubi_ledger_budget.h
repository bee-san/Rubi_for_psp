/* The memory ledger's budget table: one #define per item (its worst case in bytes) and per pool (its limit),
 * with the source of each number. docs/design.md §3.3 explains every row; tools/check_ledger.py reads this file
 * with the same integer arithmetic the C code uses, fails the gate when a pool's worst case exceeds its limit or a
 * built module needs more memory than its declared size, and prints the table. Raising a number is a deliberate
 * act the pull request must justify (AGENTS.md, memory rule 5).
 *
 * Only plain unsigned integer arithmetic (+ - * / and parentheses) and other RUBI_ names: no casts, no sizeof. */
#ifndef RUBI_LEDGER_BUDGET_H
#define RUBI_LEDGER_BUDGET_H

#define RUBI_PAGE 4096u
#define RUBI_KIB 1024u

/* ---- Pool "kernel": the kernel partition (P1), from game start to exit. Shared with the firmware and every
 * other plugin; its free size during a game is unmeasured (design §17). The resident module takes no block: its
 * rings are in its own bss, so the module row covers them, and its one thread's stack is the other row. */
#define RUBI_TEXT_RING (8u * RUBI_KIB)                /* the latest raw hooked lines [estimate: 40-80 lines] */
#define RUBI_LOG_RING (2u * RUBI_KIB)                 /* flushed only at start, while frozen, on a fatal error */
/* rubi.prx as loaded: text + data + bss (with both rings), rounded up to pages. The skeleton's module is 16 KiB
 * [measured: build/psp/release/rubi.elf, `_end` page-rounded]; the budget is the design's [estimate] for the whole
 * resident module (about 28 KiB of code plus the rings and the catalogue's record buffer). */
#define RUBI_BUDGET_RESIDENT_MODULE (48u * RUBI_KIB)
#define RUBI_STACK_RESIDENT (4u * RUBI_KIB)           /* RubiMain [estimate]; painted in the debug build */
#define RUBI_BUDGET_RESIDENT_STACK RUBI_STACK_RESIDENT
#define RUBI_WORST_KERNEL (RUBI_BUDGET_RESIDENT_MODULE + RUBI_BUDGET_RESIDENT_STACK)
#define RUBI_LIMIT_KERNEL (64u * RUBI_KIB)            /* a deliberate cap (design §3.3) */

/* ---- Pool "game": the game's user partition (P2), code-hook titles only, from game start to exit. */
#define RUBI_HOOK_SITES_MAX 6u                        /* Luna's most sites a title [cited: Rubi core/hook_luna_psp.inc] */
#define RUBI_HOOK_TRAMPOLINE 128u
#define RUBI_HOOK_SLOT 528u                           /* 16 B header + 512 B of text */
#define RUBI_HOOK_HEADER 64u
#define RUBI_BUDGET_HOOK_BLOCK RUBI_PAGE              /* 6 x (128 + 528) + 64 = 4,000 B, one page */
#define RUBI_WORST_GAME RUBI_BUDGET_HOOK_BLOCK
#define RUBI_LIMIT_GAME RUBI_PAGE

/* ---- Pool "extra": P9, else P8, else P11 (P1 under PPSSPP), only while the overlay is open. */
#define RUBI_BUDGET_UI_MODULE (320u * RUBI_KIB)       /* rubi_ui.prx [estimate from measured object sizes, design §3.3] */
#define RUBI_STACK_UI (32u * RUBI_KIB)                /* RubiUi [estimate]; VOCR used 3,080 B [measured: PPSSPP] */
#define RUBI_BUDGET_UI_STACK RUBI_STACK_UI
#define RUBI_SCREEN_W 480u
#define RUBI_SCREEN_H 272u
#define RUBI_BUDGET_FRAME_BACKUP (RUBI_SCREEN_W * RUBI_SCREEN_H * 4u)    /* 8888; 522,240 B */
#define RUBI_BUDGET_FONT (256u * RUBI_KIB)            /* rubi.rfnt [estimate: 12 px JIS X 0208 is 137,580 B] */
#define RUBI_BUDGET_DICT_ARENA (64u * RUBI_KIB)       /* Rubi's lookup arena [cited: docs/local-dictionaries.md] */
#define RUBI_BUDGET_READINGS (64u * RUBI_KIB)         /* sentence readings [estimate] */
#define RUBI_BUDGET_OCR_MODEL 819792u                 /* VOCR6.2_S_w8.vocr [measured: file] */
#define RUBI_BUDGET_OCR_ARENA 118432u                 /* w8f tile 4, up to 1,024 px [measured: PPSSPP profile] */
#define RUBI_BUDGET_OCR_CTX 3920u                     /* vocr_model + vocr_ctx [measured: PPSSPP profile] */
#define RUBI_BUDGET_OCR_GREY (RUBI_SCREEN_W * RUBI_SCREEN_H)            /* 130,560 B */
#define RUBI_BUDGET_OCR_LINES 25355u                  /* vocr_lines, full screen [cited: vita-vn-ocr psp/README.md] */
#define RUBI_BUDGET_ANKI_ARENA 90112u                 /* Rubi's card arena [cited: Rubi docs/memory-ledger.md] */
#define RUBI_BUDGET_ANKI_JPEG (128u * RUBI_KIB)       /* a 480 x 272 baseline JPEG and encoder state [estimate] */
#define RUBI_WORST_EXTRA_OCR (RUBI_BUDGET_OCR_MODEL + RUBI_BUDGET_OCR_ARENA + RUBI_BUDGET_OCR_CTX + \
                              RUBI_BUDGET_OCR_GREY + RUBI_BUDGET_OCR_LINES)
#define RUBI_WORST_EXTRA (RUBI_BUDGET_UI_MODULE + RUBI_BUDGET_UI_STACK + RUBI_BUDGET_FRAME_BACKUP + RUBI_BUDGET_FONT + \
                          RUBI_BUDGET_DICT_ARENA + RUBI_BUDGET_READINGS + RUBI_WORST_EXTRA_OCR + \
                          RUBI_BUDGET_ANKI_ARENA + RUBI_BUDGET_ANKI_JPEG)
#define RUBI_RESERVE_EXTRA (1024u * RUBI_KIB)         /* left free beside us [estimate, design §3.4] */
#define RUBI_RESERVE_EXTRA_PPSSPP (256u * RUBI_KIB)   /* under PPSSPP, where the pool is P1 */
/* The limit is what a partition must have free for the full overlay, minus the reserve: the overlay itself
 * checks max_free >= worst case + reserve at every open (design §3.4). 2,621,440 B: 26,293 B over the worst case. */
#define RUBI_LIMIT_EXTRA (2560u * RUBI_KIB)

/* Declared sizes of the built modules (page-rounded text + data + bss); check_ledger.py --module checks them. */
#define RUBI_MODULE_RESIDENT_DECLARED RUBI_BUDGET_RESIDENT_MODULE
#define RUBI_MODULE_UI_DECLARED RUBI_BUDGET_UI_MODULE

#endif
