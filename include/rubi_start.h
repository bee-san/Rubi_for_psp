/* What module_start does after the boot guard (design §12): a pure decision, host-tested (AGENTS.md rule 7). */
#ifndef RUBI_START_H
#define RUBI_START_H
enum {
    RUBI_START_RUN = 0,       /* install and stay resident */
    RUBI_START_INERT_SAFE,    /* a safe start: install nothing, write the record complete, unload */
    RUBI_START_INERT_NO_DISC, /* no disc ID (homebrew, the CFW's menu) */
    RUBI_START_INERT_L_HELD,  /* L held at start */
};
/* safe: the boot guard chose a safe start; have_disc: a disc ID was read; l_held: L (and not R) is held. */
int rubi_start_decide(int safe, int have_disc, int l_held);
/* The log line's reason for an inert start ("" for RUBI_START_RUN). sticky: failures >= 2 (safe until reset). */
const char *rubi_start_reason(int decision, int sticky);
#endif
