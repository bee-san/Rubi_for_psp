/* The close rule in the open overlay (design §7, ADR-0008): the toggle (L + R) closes only when all its buttons are
 * pressed from released within 300 ms of each other, so a trigger held to scroll a definition and then the other one
 * does not close it. Buttons held when the overlay opened (the chord itself) count only after they are released and
 * pressed again. A single-button toggle closes on a fresh press. Platform-neutral, host-tested. */
#ifndef RUBI_UI_CHORD_H
#define RUBI_UI_CHORD_H
#include <stdint.h>

#define RUBI_CLOSE_WINDOW_US 300000u

typedef struct {
    uint32_t mask;          /* the toggle's buttons */
    uint32_t down;          /* the mask's buttons down at the last step */
    uint32_t pressed_at[16];/* per button of the mask: the time of its fresh press, 0 if not fresh */
} RubiCloseRule;

void rubi_close_init(RubiCloseRule *c, uint32_t mask, uint32_t held_now);
/* One input step: 1 when the overlay closes. */
int rubi_close_step(RubiCloseRule *c, uint32_t buttons, uint32_t now_us);
#endif
