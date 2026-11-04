/* The one Vita SDK header Rubi for Vita's core reaches on the PSP: core/config.h includes include/vjo_api.h, which
 * includes <psp2common/types.h> for the declarations of its Vita syscalls (vjoWaitEvent's SceUInt32) unless VJO_HOST is
 * defined. The PSP build never calls those syscalls; it needs only the type to parse their declarations (design §13,
 * ADR-0006: compat/ holds the headers Rubi's core expects). This shim declares exactly the Vita types vjo_api.h uses at
 * the pinned submodule commit (675272cf), so a bump that needs another one fails to compile here instead of guessing.
 * The typedef is pspsdk's own (psptypes.h: typedef uint32_t SceUInt32), so the two may meet in one file; psptypes.h
 * itself is not included: its u16, u32 and u64 typedefs would clash with core/local_dict.c's functions of those names. */
#ifndef RUBI_COMPAT_PSP2COMMON_TYPES_H
#define RUBI_COMPAT_PSP2COMMON_TYPES_H
#include <stdint.h>
typedef uint32_t SceUInt32;
#endif
