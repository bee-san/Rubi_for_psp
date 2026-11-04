#include "../include/rubi_start.h"

int rubi_start_decide(int safe, int have_disc, int l_held)
{
    if (safe)
        return RUBI_START_INERT_SAFE; /* first: a safe start reads nothing more */
    if (!have_disc)
        return RUBI_START_INERT_NO_DISC;
    if (l_held)
        return RUBI_START_INERT_L_HELD;
    return RUBI_START_RUN;
}

const char *rubi_start_reason(int decision, int sticky)
{
    switch (decision) {
    case RUBI_START_INERT_SAFE:
        return sticky ? "safe start: two starts in a row did not complete; Rubi stays off until boot.txt is reset "
                        "(hold L + R while a game starts, or delete boot.txt)"
                      : "safe start: the last start did not complete; nothing is installed this time (boot.txt)";
    case RUBI_START_INERT_NO_DISC: return "no disc ID (homebrew or the CFW's menu): Rubi stays off";
    case RUBI_START_INERT_L_HELD: return "L held at start: Rubi stays off for this game session";
    default: return "";
    }
}
