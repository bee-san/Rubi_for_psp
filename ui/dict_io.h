/* Rubi for Vita's platform interface for its dictionary code (core/platform.h VjoPlatform.file_open, core/file.h
 * VjoFile), on the PSP's kernel file API (design §8). Rubi's core/local_dict.c makes the reads: its page cache's 4 KiB
 * page reads, its 256 B header read and its payload reads; each is one sceIoRead here (again after a short read), with
 * a sceIoLseek only when the file is not already at that offset, as Rubi for Vita's shell/platform_vita.c does one
 * sceIoPread a read. Read-only; no allocation: the file slots are in the caller's RubiDictIo. Not thread-safe: one
 * lookup at a time (RubiUi). */
#ifndef RUBI_UI_DICT_IO_H
#define RUBI_UI_DICT_IO_H
#include <stdint.h>
#include "platform.h" /* Rubi: VjoPlatform, VjoFile */

/* Files open at once: the eight dictionaries local_dictionaries may name (VJO_LOCAL_MAX_DICTS), one that
 * vjo_local_read_page opens without a session, and one spare. */
#define RUBI_DICT_IO_FILES 10

typedef struct RubiDictIo RubiDictIo;

typedef struct {
    int fd;       /* the kernel's descriptor; -1: the slot is free */
    uint64_t pos; /* the file's offset after the last call, UINT64_MAX when unknown (after an error) */
    uint64_t size;
    RubiDictIo *io;
} RubiDictIoFile;

/* Counters since rubi_dict_io_reset (the lookup log's reads, design §8's page reads). */
typedef struct {
    uint32_t reads, bytes; /* VjoFile.read calls and the bytes they asked for */
    uint32_t seeks;        /* sceIoLseek calls the reads needed */
    uint32_t opens, closes, errors;
    uint32_t read_us;      /* time inside the reads (sceKernelGetSystemTimeWide) */
} RubiDictIoCounts;

struct RubiDictIo {
    RubiDictIoFile files[RUBI_DICT_IO_FILES];
    RubiDictIoCounts counts;
    int last_error; /* the kernel's rc of the last failed call, for the log; 0 if none */
};

/* Makes p a platform on io: file_open (ud = io) and now_us; the rest of p (the session, the text generation) is left
 * as it is. Every slot starts free. */
void rubi_dict_io_init(RubiDictIo *io, VjoPlatform *p);
void rubi_dict_io_reset(RubiDictIo *io);
/* Files open now: 0 once the session is closed (the tests check it after every error). */
int rubi_dict_io_open_files(const RubiDictIo *io);
/* Whether path can be opened for reading (opened and closed again, nothing read): the overlay's "No dictionary"
 * message (design §12). Not counted as an open. */
int rubi_dict_io_exists(const char *path);
#endif
