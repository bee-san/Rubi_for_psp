/* The data directory: the directory of rubi.prx from the path the CFW passes to module_start (ARK-4 and PRO pass
 * it as argp), else the first candidate that exists (design §15). */
#ifndef RUBI_PATHS_H
#define RUBI_PATHS_H
#define RUBI_PATH_MAX 96
/* The directory of a plugin path, with its trailing slash: "ms0:/SEPLUGINS/rubi/rubi.prx" -> "ms0:/SEPLUGINS/rubi/".
 * Returns 1 if args/argp hold such a path (a device "xx0:", a '/', NUL-terminated within args and cap), else 0. */
int rubi_dir_from_argp(int args, const char *argp, char *out, int cap);
/* The candidates when there is no path (PPSSPP passes none), in order. */
extern const char *const rubi_dir_candidates[];
#define RUBI_DIR_CANDIDATES 3
#endif
