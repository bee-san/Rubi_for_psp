# rubi_ui_libs.prx: the overlay's libraries alone, for the gate (main.c says why). make -C ui/libcheck
TARGET = rubi_ui_libs
include ../overlay.mk
vpath %.c ..
OBJS = main.o $(RUBI_OVERLAY_OBJS) shared.o
INCDIR = .. ../../include ../../third_party/Rubi_for_vita/core
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -ffunction-sections \
         -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11
# No --gc-sections: it drops .lib.ent, the syslib exports.
LDFLAGS = -Wl,-Map=rubi_ui_libs.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
EXTRA_CLEAN = *.su *.ci rubi_ui_libs.map
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
