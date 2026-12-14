/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Expunging an idle ata.device must release each controller once.
    Exec's low-memory handler expunges unused devices, so a program that
    runs short of memory reaches this path without opening ata.device.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/alerts.h>
#include <exec/execbase.h>
#include <exec/libraries.h>
#include <proto/exec.h>

static volatile ULONG alerts, lastalert;

/* Record alerts instead of opening a requester that would stop the test. */
AROS_UFH2(void, TestAlert,
    AROS_UFHA(ULONG, alertNum, D7),
    AROS_UFHA(struct ExecBase *, sysbase, A6))
{
    AROS_USERFUNC_INIT

    alerts++;
    lastalert = alertNum;

    AROS_USERFUNC_EXIT
}

int main(void)
{
    struct Device *dev;
    APTR oldalert;
    BOOL removed, daemon;
    UWORD opencnt;

    Forbid();
    dev = (struct Device *)FindName(&SysBase->DeviceList, "ata.device");
    opencnt = dev ? dev->dd_Library.lib_OpenCnt : 0;
    Permit();

    if (!dev || opencnt)
    {
        bug("ATA EXPUNGE TEST: ata.device %s, skipped\n",
            dev ? "in use" : "not loaded");
        return 0;
    }

    oldalert = SetFunction((struct Library *)SysBase, -18 * LIB_VECTSIZE,
                           (APTR)TestAlert);

    Forbid();
    RemDevice(dev);
    removed = FindName(&SysBase->DeviceList, "ata.device") == NULL;
    daemon = FindTask("ATA.daemon") != NULL;
    Permit();

    SetFunction((struct Library *)SysBase, -18 * LIB_VECTSIZE, oldalert);

    if (alerts)
        bug("ATA EXPUNGE FAIL: %lu alert(s), last %08lx\n", alerts, lastalert);
    if (removed && daemon)
        bug("ATA EXPUNGE FAIL: device expunged but its daemon still runs\n");

    bug("ATA EXPUNGE TEST: device %s, %lu alert(s)\n",
        removed ? "expunged" : "kept", alerts);

    return (alerts || (removed && daemon)) ? 20 : 0;
}
