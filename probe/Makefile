# rubi_probe.prx, the debug build's test module (design §17 item 2; include/rubi_probe_mod.h). make -C probe
TARGET = rubi_probe
OBJS = main.o
INCDIR = ../include
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -fno-builtin-memset -ffunction-sections \
         -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11
# No --gc-sections: it drops .lib.ent, the syslib exports.
LDFLAGS = -Wl,-Map=rubi_probe.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS =
EXTRA_CLEAN = *.su *.ci rubi_probe.map
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
