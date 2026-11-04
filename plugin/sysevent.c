/* Suspend and resume (design §6.6): the overlay is closed before a suspend is allowed (the close writes nothing: the
 * Memory Stick goes down with the suspend), and a resume tells RubiMain that the watchdog's clocks jumped. PPSSPP has
 * no sysevent library [cited: PPSSPP 1.20.4 Core/HLE/HLETables.cpp registers none]: there the registration fails and is
 * logged. */
#include <pspkernel.h>
#include <pspsysevent.h>
#include "rubi.h"

#define EV_SUSPEND_QUERY 0x00000100     /* a cancel can still be sent [cited: uOFW include/sysmem_sysevent.h:15] */
#define EV_RESUME_COMPLETED 0x00400000  /* [cited: uOFW include/sysmem_sysevent.h] */
#define EV_MASK_SUSPEND_RESUME 0x00FFFF00 /* SCE_SUSPEND_EVENTS | SCE_RESUME_EVENTS */

static int on_event(int ev, char *name, void *param, int *result)
{
    (void)name;
    (void)param;
    (void)result;
    if (ev == EV_SUSPEND_QUERY)
        rubi_overlay_suspend();
    else if (ev == EV_RESUME_COMPLETED)
        g_rubi.resumed = 1;
    return 0; /* never refuse a suspend */
}

static PspSysEventHandler handler = {
    sizeof(PspSysEventHandler), "RubiSysEvent", EV_MASK_SUSPEND_RESUME, on_event, 0, 0, NULL, {0},
};

static int registered;

void rubi_sysevent_install(void)
{
    int rc = sceKernelRegisterSysEventHandler(&handler);
    registered = rc >= 0;
    if (rc < 0)
        rubi_log("suspend handler: not registered (0x%08x)", (unsigned)rc);
}

void rubi_sysevent_uninstall(void)
{
    if (registered)
        sceKernelUnregisterSysEventHandler(&handler);
    registered = 0;
}
