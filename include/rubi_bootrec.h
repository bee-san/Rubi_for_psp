/* boot.txt's one record, at a fixed size: Rubi for Vita's vjoboot1 line (core/boot_guard.c) padded with spaces to
 * RUBI_BOOT_RECORD_BYTES and always overwritten in place, so the file never grows or shrinks (design §12). Rubi's
 * parser skips the spaces. */
#ifndef RUBI_BOOTREC_H
#define RUBI_BOOTREC_H
#include "boot_guard.h"
#define RUBI_BOOT_RECORD_BYTES VJO_BOOT_RECORD_MAX /* 160: the line, spaces, then '\n' */
/* The record's bytes (no NUL). Returns RUBI_BOOT_RECORD_BYTES, or -1 if the line does not fit. */
int rubi_bootrec_fixed(const VjoBootRecord *r, char out[RUBI_BOOT_RECORD_BYTES]);

#define RUBI_BOOT_STAGE_HOOKS 2 /* the display and controller hooks are in (Rubi's VJO_BOOT_STAGE_SHELL slot) */

/* A power-off is not a crash (design §12, ADR-0011). Called after vjo_boot_decide(prev, ..., next): a previous normal
 * start that did not complete but reached stage 2 (its hooks were in) with its session line saying open=0 (its
 * overlay was closed) keeps its failure count, so that power-offs and flat batteries alone never make safe mode sticky;
 * the next start is still a safe one. has_session: boot.txt had the session line. Returns 1 when it changed next. */
int rubi_boot_poweroff_adjust(const VjoBootRecord *prev, int has_session, int prev_open, VjoBootRecord *next);
#endif
