/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run last in Startup-Sequence on a small floppy machine. Like a
    legacy CLI takeover, close the two standard streams and never return
    to the boot shell that supplied them.
*/
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <intuition/intuitionbase.h>
#include <proto/alib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

int main(void)
{
    BPTR input = Input(), output = Output();
    BOOL opened = Write(output, "console\n", 8) == 8 && IntuitionBase->FirstScreen;
    BPTR err = Open("ERR:", MODE_NEWFILE);
    BOOL errorOK = err && Write(err, "error\n", 6) == 6;
    if (err)
    {
        BPTR old = SelectErrorOutput(err);
        errorOK &= ErrorOutput() == err;
        SelectErrorOutput(old);
        Close(err);
    }

    /* The default stream follows SelectOutput without owning it. */
    BPTR sink = Open("NIL:", MODE_NEWFILE);
    SelectOutput(sink);
    errorOK &= sink && ErrorOutput() == sink;
    SelectOutput(output);
    if (sink)
        Close(sink);

    SetConsoleTask(NULL);
    SelectInput(BNULL);
    SelectOutput(BNULL);
    BOOL closed = Close(input) && Close(output);
    BOOL screen = CloseWorkBench() && !IntuitionBase->FirstScreen;
    bug("CLOSE BOOT CONSOLE: open %ld error %ld close %ld screen %ld\n",
        (LONG)opened, (LONG)errorOK, (LONG)closed, (LONG)screen);
    for (;;)
        Wait(0);
}
