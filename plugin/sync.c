/* The resident module's critical section and clock: the hooks, RubiMain and RubiUi share the freeze and the pad, and
 * every change to them happens with interrupts suspended (one core: nothing else runs meanwhile). */
#include <pspkernel.h>
#include <pspintrman.h>
#include "rubi.h"

unsigned rubi_lock(void) { return (unsigned)sceKernelCpuSuspendIntr(); }

void rubi_unlock(unsigned s) { sceKernelCpuResumeIntr(s); }

uint32_t rubi_now_us(void) { return (uint32_t)sceKernelGetSystemTimeLow(); }
