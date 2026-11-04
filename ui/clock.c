#include "clock.h"

int rubi_clock_plan(int want_cpu, const RubiClock *game, RubiClock *target)
{
    *target = *game;
    if (want_cpu != RUBI_CLOCK_OCR_CPU || game->cpu <= 0 || game->cpu >= RUBI_CLOCK_OCR_CPU)
        return 0; /* ocr_clock = game, an unknown clock, or already at 333 MHz or above: never lowered */
    target->cpu = RUBI_CLOCK_OCR_CPU;
    target->bus = RUBI_CLOCK_OCR_BUS;
    return 1;
}

int rubi_clock_took(const RubiClock *target, const RubiClock *read_back)
{
    return read_back->cpu == target->cpu && read_back->bus == target->bus;
}
