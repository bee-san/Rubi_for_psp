#include <string.h>
#include "check.h"
#include "rubi_paths.h"

int main(void)
{
    char d[RUBI_PATH_MAX];
    const char *p = "ms0:/SEPLUGINS/rubi/rubi.prx";
    CHECK(rubi_dir_from_argp((int)strlen(p) + 1, p, d, sizeof(d)) && !strcmp(d, "ms0:/SEPLUGINS/rubi/"));
    p = "ef0:/SEPLUGINS/rubi/rubi.prx";
    CHECK(rubi_dir_from_argp((int)strlen(p) + 1, p, d, sizeof(d)) && !strcmp(d, "ef0:/SEPLUGINS/rubi/"));
    /* not NUL-terminated within args */
    CHECK(!rubi_dir_from_argp((int)strlen(p), p, d, sizeof(d)) && d[0] == 0);
    CHECK(!rubi_dir_from_argp(0, NULL, d, sizeof(d)));
    CHECK(!rubi_dir_from_argp(5, "rubi", d, sizeof(d)));
    CHECK(!rubi_dir_from_argp(10, "ms0:rubi", d, sizeof(d)));
    CHECK(!rubi_dir_from_argp(2, "", d, sizeof(d)));
    /* too long for out */
    CHECK(!rubi_dir_from_argp((int)strlen(p) + 1, p, d, 10));
    CHECK(!strcmp(rubi_dir_candidates[0], "ms0:/PSP/PLUGINS/rubi/"));
    DONE();
}
