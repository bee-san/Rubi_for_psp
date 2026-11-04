#include "../include/rubi_paths.h"

const char *const rubi_dir_candidates[RUBI_DIR_CANDIDATES] = {
    "ms0:/PSP/PLUGINS/rubi/",
    "ms0:/SEPLUGINS/rubi/",
    "ef0:/SEPLUGINS/rubi/",
};

int rubi_dir_from_argp(int args, const char *argp, char *out, int cap)
{
    int len = 0, slash = -1, colon = -1, i;
    if (out && cap > 0)
        out[0] = 0;
    if (!argp || args <= 0 || !out || cap <= 0)
        return 0;
    while (len < args && argp[len])
        len++;
    if (len >= args || len == 0) /* not NUL-terminated within args, or empty */
        return 0;
    for (i = 0; i < len; i++) {
        if (argp[i] == ':' && colon < 0)
            colon = i;
        if (argp[i] == '/')
            slash = i;
    }
    if (colon < 1 || slash <= colon || slash + 1 >= cap)
        return 0;
    for (i = 0; i <= slash; i++)
        out[i] = argp[i];
    out[slash + 1] = 0;
    return 1;
}
