# The overlay's libraries (docs/overlay.md) for rubi_ui.prx: renderer, fonts and the built-in font, layout, navigation,
# the box drawer and screens. A Makefile in ui/ that builds the UI module includes this and links $(RUBI_OVERLAY_OBJS). Besides
# these, the libraries need two sources that other parts of the module use too (compile each only once there):
#   third_party/Rubi_for_vita/core/utf.c (Rubi for Vita's UTF-8 code)
#   core/fmt.c (rubi_fmt, the messages' formatter)
# They draw Rubi's vjo_styled_entry output (core/styled.h's VjoStyled) without calling styled.c: the dictionary part
# builds it. overlay_shared.c compiles the Rubi for Vita files only the overlay uses (text_rows.c, linebreak.c) here,
# so no object lands in the submodule. ui/libcheck/ builds all of it alone, for the gate's size and stack checks.
RUBI_OVERLAY_OBJS = render.o font.o font_builtin.o layout.o nav.o boxdraw.o screens.o overlay_shared.o
RUBI_OVERLAY_INCDIR = ../include ../third_party/Rubi_for_vita/core
