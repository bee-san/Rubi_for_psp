/* The CPU clock while OCR runs (design §4, ADR-0004): 333/166 MHz when ocr_clock = 333 and the game runs slower, never
 * a lower clock than the game's; RubiUi reads the clock back (ARK-4's clock setting makes the call a no-op that returns
 * 0 [cited: ARK-4 core/systemctrl/src/cpuclock.c:40-60]), logs what OCR ran at, and restores the game's clock before
 * the game resumes. Platform-neutral, host-tested; ui/main.c makes the scePower calls. */
#ifndef RUBI_UI_CLOCK_H
#define RUBI_UI_CLOCK_H

#define RUBI_CLOCK_OCR_CPU 333
#define RUBI_CLOCK_OCR_BUS 166

typedef struct {
    int cpu, bus; /* MHz */
} RubiClock;

/* want_cpu: 333 (ocr_clock = 333) or 0 (ocr_clock = game). Returns 1 and the target when the clock should change. */
int rubi_clock_plan(int want_cpu, const RubiClock *game, RubiClock *target);
/* After the change: 1 when the clock read back is the target (else a CFW setting kept the game's). */
int rubi_clock_took(const RubiClock *target, const RubiClock *read_back);
#endif
