# rubi_ui.prx, the overlay module (design §3.1): loaded into the extra partition while the overlay is open.
#   make -C ui [RUBI_SELFTEST=1]
TARGET = rubi_ui
RUBI = ../third_party/Rubi_for_vita
# shared.c compiles the platform-neutral code (core/, ui/) into this directory.
OBJS = main.o mem.o shared.o
INCDIR = ../include $(RUBI)/core $(RUBI)/kernel
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -ffunction-sections \
         -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11
ifeq ($(RUBI_SELFTEST),1)
CFLAGS += -DRUBI_SELFTEST
endif
# No --gc-sections: it drops .lib.ent, the syslib exports.
LDFLAGS = -Wl,-Map=rubi_ui.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS = -lpspge_driver -lpsppower_driver
EXTRA_CLEAN = *.su *.ci rubi_ui.map
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
