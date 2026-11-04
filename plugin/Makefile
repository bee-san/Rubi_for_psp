# rubi.prx, the resident kernel module. make -C plugin [RUBI_SELFTEST=1 | RUBI_DEBUG=1]
TARGET = rubi
RUBI = ../third_party/Rubi_for_vita
# shared.c compiles core/ and the Rubi for Vita files the resident module needs into this directory (the
# submodules are never written to).
OBJS = main.o mem.o log.o io.o boot.o probe.o discid.o shared.o sync.o
# The overlay's machinery (docs/display.md) in the release and self-test builds. The debug build stays part 1's memory
# probe build: with both it would need about 61 KB, over the module's 48 KiB row (docs/display.md, "The debug build").
ifneq ($(RUBI_DEBUG),1)
OBJS += hooks.o overlay.o sysevent.o
endif
INCDIR = ../include $(RUBI)/core $(RUBI)/kernel
# -fno-builtin-memset: gcc may reuse memset's return value as the pointer (C says it returns its first argument), and
# PPSSPP 1.20.4's kernel memset returns 0 [cited: PPSSPP v1.20.4 Core/HLE/sceKernelInterrupt.cpp:893-899]; a loop
# after a memset then wrote from address 0 [measured: the debug build under PPSSPPHeadless].
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -fno-builtin-memset \
         -ffunction-sections -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11
ifeq ($(RUBI_SELFTEST),1)
CFLAGS += -DRUBI_SELFTEST
endif
# The debug build (the -debug zip): the release build plus the memory probe, debug/dprobe.c (design §17).
ifeq ($(RUBI_DEBUG),1)
CFLAGS += -DRUBI_DEBUG
OBJS += debug/dprobe.o
endif
# No --gc-sections: it drops .lib.ent, the syslib exports (module_start, module_start_thread_parameter).
LDFLAGS = -Wl,-Map=rubi.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS = -lpspctrl_driver -lpspsystemctrl_kernel
ifeq ($(RUBI_DEBUG),1)
LIBS += -lpspdisplay_driver
endif
EXTRA_CLEAN = *.su *.ci rubi.map debug/*.o debug/*.su debug/*.ci
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
