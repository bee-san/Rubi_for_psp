# The dictionary's part of the UI module (docs/design.md §8): ui/dict.c, ui/dict_io.c, ui/readings.c (and
# ui/dict_selftest.c in RUBI_SELFTEST builds), compat/libc_psp.c, and the Rubi for Vita core files they need,
# compiled from the submodule into the including directory (never into the submodule), as plugin/shared.c keeps the
# resident module's objects out of core/.
#
# The including Makefile sets RUBI_ROOT (the repository's root, relative to its directory) first, then adds
# $(RUBI_DICT_OBJS) to OBJS and $(RUBI_DICT_INCDIR) to INCDIR before pspsdk's build.mak:
#   RUBI_ROOT = ..
#   include $(RUBI_ROOT)/ui/dict.mk
#   OBJS = main.o mem.o ... $(RUBI_DICT_OBJS)
#   INCDIR = ... $(RUBI_DICT_INCDIR)
RUBI_ROOT ?= ..
RUBI_DICT_VITA_CORE = $(RUBI_ROOT)/third_party/Rubi_for_vita/core
# What Rubi's lookup at a cursor (core/client.c vjo_overlay_lookup_at, core/local_dict.c), its entry's styled text
# (core/styled.c) and its sentence readings (core/sentence_reading.c) need, and nothing else: their undefined symbols
# with psp-nm -u, closed. (core/textnorm.c, word_key.c and pitch.c are not among them: the card and the exporter use
# them.)
RUBI_DICT_CORE = local_dict utf textjoin arena client textfilter entries styled sentence_reading furigana
RUBI_DICT_UI = dict dict_io readings
ifeq ($(RUBI_SELFTEST),1)
RUBI_DICT_UI += dict_selftest
endif
RUBI_DICT_OBJS = $(addprefix ui_,$(addsuffix .o,$(RUBI_DICT_UI))) compat_libc_psp.o \
                 $(addprefix vjo_,$(addsuffix .o,$(RUBI_DICT_CORE)))
# compat first: its psp2common/types.h is the one Rubi's include/vjo_api.h finds
RUBI_DICT_INCDIR = $(RUBI_ROOT)/compat $(RUBI_ROOT)/ui $(RUBI_DICT_VITA_CORE) $(RUBI_ROOT)/third_party/Rubi_for_vita/include

ui_%.o: $(RUBI_ROOT)/ui/%.c
	$(CC) $(CFLAGS) -c -o $@ $<
compat_%.o: $(RUBI_ROOT)/compat/%.c
	$(CC) $(CFLAGS) -c -o $@ $<
vjo_%.o: $(RUBI_DICT_VITA_CORE)/%.c
	$(CC) $(CFLAGS) -c -o $@ $<
