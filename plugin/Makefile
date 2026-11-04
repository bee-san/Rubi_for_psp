# rubi.prx, the resident kernel module. make -C plugin [RUBI_SELFTEST=1] [OUT=dir]
TARGET = rubi
RUBI = ../third_party/Rubi_for_vita
# shared.c compiles core/ and the Rubi for Vita files the resident module needs into this directory (the
# submodules are never written to).
OBJS = main.o mem.o log.o io.o boot.o probe.o discid.o shared.o
INCDIR = ../include $(RUBI)/core
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -ffunction-sections \
         -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11
ifeq ($(RUBI_SELFTEST),1)
CFLAGS += -DRUBI_SELFTEST
endif
# No --gc-sections: it drops .lib.ent, the syslib exports (module_start, module_start_thread_parameter).
LDFLAGS = -Wl,-Map=rubi.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS = -lpspctrl_driver
EXTRA_CLEAN = *.su *.ci rubi.map
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
