/* boot.txt's one record, at a fixed size: Rubi for Vita's vjoboot1 line (core/boot_guard.c) padded with spaces to
 * RUBI_BOOT_RECORD_BYTES and always overwritten in place, so the file never grows or shrinks (design §12). Rubi's
 * parser skips the spaces. */
#ifndef RUBI_BOOTREC_H
#define RUBI_BOOTREC_H
#include "boot_guard.h"
#define RUBI_BOOT_RECORD_BYTES VJO_BOOT_RECORD_MAX /* 160: the line, spaces, then '\n' */
/* The record's bytes (no NUL). Returns RUBI_BOOT_RECORD_BYTES, or -1 if the line does not fit. */
int rubi_bootrec_fixed(const VjoBootRecord *r, char out[RUBI_BOOT_RECORD_BYTES]);
#endif
