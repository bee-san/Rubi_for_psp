# rubi_dicttest.prx, the dictionary's self-test module (ui/dicttest/main.c; never released):
#   make -C ui/dicttest RUBI_SELFTEST=1
# Built as the UI module is (a kernel module, the kernel's libraries only, no newlib, no --gc-sections: it drops the
# syslib exports), with the dictionary's objects from ui/dict.mk.
TARGET = rubi_dicttest
RUBI_SELFTEST = 1
RUBI_ROOT = ../..
include $(RUBI_ROOT)/ui/dict.mk
OBJS = main.o shared.o $(RUBI_DICT_OBJS)
INCDIR = $(RUBI_DICT_INCDIR) $(RUBI_ROOT)/include
CFLAGS = -Os -G0 -Wall -Wextra -Werror -Wno-unused-parameter -fno-pic -fno-builtin-printf -ffunction-sections \
         -fdata-sections -fstack-usage -fcallgraph-info=su -std=gnu11 -DRUBI_SELFTEST
LDFLAGS = -Wl,-Map=rubi_dicttest.map
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LIBS =
EXTRA_CLEAN = *.su *.ci rubi_dicttest.map
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
