/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Boot from a test disk without Workbench windows or a visible CLI. */
#include <aros/debug.h>
#include <intuition/intuitionbase.h>
#include <proto/intuition.h>
#include <proto/dos.h>

int main(void)
{
    struct Screen *wb = (struct Screen *)OpenWorkBench();
    ULONG failures = 0;

    if (!wb || wb->FirstWindow || wb->NextScreen)
        return RETURN_FAIL;
    if (!CloseScreen(wb))
        failures++;
    /* Kickstart 3.1 restores a valid desktop for the application after
     * the last screen is closed. CloseWorkBench must then remove it. */
    wb = IntuitionBase->FirstScreen;
    if (!wb || (wb->Flags & SCREENTYPE) != WBENCHSCREEN || (struct Screen *)OpenWorkBench() != wb)
        failures++;
    if (!CloseWorkBench() || IntuitionBase->FirstScreen)
        failures++;
    if (CloseWorkBench())
        failures++;
    bug("CLOSE WB VIEW TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
