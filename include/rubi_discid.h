/* The running game's disc ID ("ULJM05467"), from the disc's UMD_DATA.BIN or PARAM.SFO (design §5.1). Pure
 * parsers; plugin/discid.c reads the files. */
#ifndef RUBI_DISCID_H
#define RUBI_DISCID_H
#include <stdint.h>
#define RUBI_DISCID_SIZE 10 /* 4 letters, 5 digits, NUL */
/* "ULJM-05467|..." -> "ULJM05467". Returns 1 on a well-formed ID, else 0 (out set to ""). */
int rubi_discid_from_umd_data(const char *buf, int len, char out[RUBI_DISCID_SIZE]);
/* PARAM.SFO's DISC_ID ("ULJM05467"), bounds-checked. Returns 1 on a well-formed ID, else 0. */
int rubi_discid_from_sfo(const uint8_t *sfo, int len, char out[RUBI_DISCID_SIZE]);
/* 1 if id is 4 upper-case letters and 5 digits. */
int rubi_discid_valid(const char *id);
#endif
