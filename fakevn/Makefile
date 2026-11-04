# fakevn's disc folder (a disc image as a directory, which PPSSPP boots as a UMD), and the same program as a
# homebrew EBOOT.PBP (no disc: the plugin must stay inert there):
#   make -C fakevn            -> disc/PSP_GAME/SYSDIR/EBOOT.BIN, disc/PSP_GAME/PARAM.SFO, disc/UMD_DATA.BIN, EBOOT.PBP
TARGET = fakevn
OBJS = main.o
CFLAGS = -O2 -G0 -Wall -Wextra -Werror
BUILD_PRX = 1
LIBS =
EXTRA_TARGETS = disc EBOOT.PBP
PSP_EBOOT_TITLE = fakevn
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

main.o: pages.h
pages.h: pages.txt ../tools/gen_fakevn_pages.py
	python3 ../tools/gen_fakevn_pages.py pages.txt pages.h

disc: $(TARGET).prx
	rm -rf disc && mkdir -p disc/PSP_GAME/SYSDIR
	cp $(TARGET).prx disc/PSP_GAME/SYSDIR/EBOOT.BIN
	mksfoex -d MEMSIZE=0 -s DISC_ID=FAKE00001 -s DISC_VERSION=1.00 -s CATEGORY=UG -s REGION=32768 'fakevn' disc/PSP_GAME/PARAM.SFO
	printf 'FAKE-00001|0000000000000001|0001|G' > disc/UMD_DATA.BIN

clean: clean-disc
clean-disc:
	rm -rf disc pages.h EBOOT.PBP PARAM.SFO
