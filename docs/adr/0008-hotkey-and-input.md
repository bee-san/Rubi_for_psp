# 0008: L + R with a 50 ms chord window; input masked while open

**Context.** Rubi for Vita opens with L + R. On a PSP the system buttons (HOME, NOTE, SCREEN, volume)
already do things, and VNs use L or R alone (backlog, skip).

**Decision.** L + R by default, configurable. A lone L or R is withheld from the game for up to 50 ms
(`hotkey_window_ms`); the chord opens the overlay and neither press reaches the game; a lone press is passed
on late by at most 50 ms (as a make event for games that read latches). While the overlay is open, and after
it closes until every button is released, the controller hooks hide the buttons from the game.

**Consequences.** Parity with Rubi for Vita. L and R reach the game up to 50 ms late; `0` turns the window off
(the game then also sees the chord's presses).

**Alternatives.** NOTE or SCREEN (kernel-only buttons, but the system also acts on them). SELECT + R (a VN
may use SELECT). A long press (slower to open).
