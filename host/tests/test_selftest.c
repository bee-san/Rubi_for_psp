/* The self-test script (core/selftest.c), the session line (core/session.c) and the frame checks (core/frame.c). */
#include <string.h>
#include "check.h"
#include "rubi_selftest.h"
#include "rubi_input.h"
#include "rubi_session.h"
#include "rubi_frame.h"

static int parse(const char *s, RubiScript *sc) { return rubi_selftest_parse(s, (int)strlen(s), sc); }

int main(void)
{
    RubiScript sc;
    int active, open, note;
    char line[RUBI_SESSION_BYTES + 1];
    RubiFb fb;
    const char *why;

    /* the script: steps in order, any case, comments, PR #5's start_buttons line ignored, CRLF */
    CHECK(parse("start_buttons = l+r\r\n; open\nframe=300 buttons=L|R\r\nframe=306 buttons=\n"
                "  frame=400 buttons=l|r|Cross   ; close\nhang_ui = block\n# end\n", &sc) == 3);
    CHECK(sc.errors == 0 && sc.hang_ui == RUBI_HANG_BLOCK);
    CHECK(sc.step[0].frame == 300 && sc.step[0].buttons == (RUBI_BTN_L | RUBI_BTN_R));
    CHECK(sc.step[1].frame == 306 && sc.step[1].buttons == 0);
    CHECK(sc.step[2].buttons == (RUBI_BTN_L | RUBI_BTN_R | RUBI_BTN_CROSS));
    CHECK(rubi_selftest_buttons(&sc, 299, &active) == 0 && !active);
    CHECK(rubi_selftest_buttons(&sc, 300, &active) == (RUBI_BTN_L | RUBI_BTN_R) && active);
    CHECK(rubi_selftest_buttons(&sc, 305, &active) == (RUBI_BTN_L | RUBI_BTN_R));
    CHECK(rubi_selftest_buttons(&sc, 306, &active) == 0 && active);
    CHECK(rubi_selftest_buttons(&sc, 100000, &active) == sc.step[2].buttons);
    CHECK(rubi_selftest_buttons(NULL, 5, &active) == 0 && !active);
    /* refused lines: an unknown button, out of order, a missing frame number, junk after the buttons */
    CHECK(parse("frame=10 buttons=L\nframe=5 buttons=R\nframe=20 buttons=FOO\nframe= buttons=L\n"
                "frame=30 buttons=R extra\nframe=40 buttons=none\nhang_ui = loop\n", &sc) == 2);
    CHECK(sc.errors == 4 && sc.first_bad == 2 && sc.step[1].frame == 40 && sc.step[1].buttons == 0);
    CHECK(sc.hang_ui == RUBI_HANG_LOOP);
    CHECK(parse("hang_ui = stuck\n", &sc) == 0 && sc.hang_ui == RUBI_HANG_STUCK);
    CHECK(parse("hang_ui = draw\n", &sc) == 0 && sc.hang_ui == RUBI_HANG_DRAW);
    CHECK(parse("hang_ui = close\n", &sc) == 0 && sc.hang_ui == RUBI_HANG_CLOSE);
    CHECK(parse("hang_ui = nonsense\n", &sc) == 0 && sc.hang_ui == RUBI_HANG_NONE);
    /* too many steps: the rest are refused, never written past the table */
    {
        char big[RUBI_SCRIPT_MAX * 32 + 64];
        int i, n = 0;
        for (i = 0; i < RUBI_SCRIPT_MAX + 5; i++)
            n += sprintf(big + n, "frame=%d buttons=%s\n", 10 + i, i % 2 ? "L" : "");
        CHECK(rubi_selftest_parse(big, n, &sc) == RUBI_SCRIPT_MAX && sc.errors == 5);
    }
    CHECK(parse("", &sc) == 0 && rubi_selftest_parse(NULL, 5, &sc) == 0);
    CHECK(rubi_selftest_button("HOME", 4) == RUBI_BTN_HOME && rubi_selftest_button("L", 1) == RUBI_BTN_L);
    CHECK(rubi_selftest_button("Lx", 2) == 0 && rubi_selftest_button("", 0) == 0);

    /* the session line: 64 B, open and the note, read back; an older boot.txt without it */
    CHECK(rubi_session_format(1, RUBI_NOTE_NONE, line) == RUBI_SESSION_BYTES);
    line[RUBI_SESSION_BYTES] = 0;
    CHECK(!strncmp(line, "rubisess1 open=1 note=- ", 24) && line[63] == '\n' && line[62] == ' ');
    CHECK(rubi_session_parse(line, RUBI_SESSION_BYTES, &open, &note) == 0 && open == 1 && note == RUBI_NOTE_NONE);
    rubi_session_format(0, RUBI_NOTE_WATCHDOG, line);
    {
        char file[160 + RUBI_SESSION_BYTES];
        memset(file, ' ', 160);
        memcpy(file, "vjoboot1 seq=3 mode=0 stage=4", 29);
        file[159] = '\n';
        memcpy(file + 160, line, RUBI_SESSION_BYTES);
        CHECK(rubi_session_parse(file, (int)sizeof(file), &open, &note) == 0 && open == 0 && note == RUBI_NOTE_WATCHDOG);
        CHECK(rubi_session_parse(file, 160, &open, &note) == -1 && open == 0 && note == RUBI_NOTE_NONE);
    }
    CHECK(rubi_session_parse("rubisess1 open=1 note=busy\n", 27, &open, &note) == 0 && open && note == RUBI_NOTE_BUSY);
    CHECK(rubi_session_parse("rubisess1 open=12 note=zzz\n", 27, &open, &note) == 0 && !open && note == RUBI_NOTE_NONE);
    CHECK(!strcmp(rubi_note_code(RUBI_NOTE_MEMORY), "mem") && !strcmp(rubi_note_code(99), "-"));
    CHECK(strstr(rubi_note_message(RUBI_NOTE_BUSY), "0.5 s") && rubi_note_message(RUBI_NOTE_NONE)[0] == 0);

    /* the frame checks: VRAM and P2 frames pass and get their uncached mirror; everything else is refused */
    CHECK(rubi_frame_check(0x04000000u, 512, 3, 0x08800000u, 24u << 20, &fb, &why));
    CHECK((uintptr_t)fb.pixels == 0x44000000u && fb.stride == 512 && fb.format == 3 && fb.width == 480);
    CHECK(rubi_frame_check(0x44088000u, 512, 3, 0x08800000u, 24u << 20, &fb, &why) && (uintptr_t)fb.pixels == 0x44088000u);
    CHECK(rubi_frame_check(0x09000000u, 512, 0, 0x08800000u, 24u << 20, &fb, &why) && (uintptr_t)fb.pixels == 0x49000000u);
    CHECK(rubi_frame_check(0x88900000u, 512, 1, 0x08800000u, 24u << 20, &fb, &why)); /* a kernel-segment alias of P2 */
    CHECK(!rubi_frame_check(0, 512, 3, 0x08800000u, 24u << 20, &fb, &why) && strstr(why, "off"));
    CHECK(!rubi_frame_check(0x04000004u, 512, 3, 0x08800000u, 24u << 20, &fb, &why) && strstr(why, "aligned"));
    CHECK(!rubi_frame_check(0x04000000u, 500, 3, 0x08800000u, 24u << 20, &fb, &why) && strstr(why, "stride"));
    CHECK(!rubi_frame_check(0x04000000u, 448, 3, 0x08800000u, 24u << 20, &fb, &why));
    CHECK(!rubi_frame_check(0x04000000u, 512, 4, 0x08800000u, 24u << 20, &fb, &why) && strstr(why, "format"));
    /* the extent: 512 x 272 x 4 = 557,056 B; a buffer that starts 1.5 MiB into VRAM runs past its 2 MiB */
    CHECK(!rubi_frame_check(0x04180000u, 512, 3, 0x08800000u, 24u << 20, &fb, &why) && strstr(why, "inside"));
    CHECK(rubi_frame_check(0x04180000u, 512, 0, 0x08800000u, 24u << 20, &fb, &why)); /* 278,528 B at 16 bit fits */
    CHECK(!rubi_frame_check(0x09FF0000u, 512, 3, 0x08800000u, 24u << 20, &fb, &why)); /* past P2's end */
    CHECK(!rubi_frame_check(0x08000000u, 512, 3, 0x08800000u, 24u << 20, &fb, &why)); /* kernel memory */
    CHECK(rubi_frame_extent(512, 3) == 557056u && rubi_frame_extent(512, 1) == 278528u);
    DONE();
}
