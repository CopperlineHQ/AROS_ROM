/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Measure the first buffered write on a fresh stream. Run on a native
    Amiga with at most 1 MiB to check the smaller default, or with Fast RAM
    and more than 1 MiB to check that the larger default is still available.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

int main(void)
{
    BPTR file = Open("NIL:", MODE_NEWFILE);
    IPTR before, after, used, expected;
    LONG written;
    BOOL closed;

    if (!file)
        return RETURN_FAIL;

    expected = AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024 &&
        AvailMem(MEMF_FAST | MEMF_LARGEST) >= 4096 ? 4096 : 1024;

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    written = FPutC(file, 'x');
    after = AvailMem(MEMF_PUBLIC);
    Permit();
    closed = Close(file);

    used = before - after;
    bug("DOS STREAM FOOTPRINT: %ld bytes; expected %ld\n", (long)used, (long)expected);
    return written == 'x' && closed && used == expected ? RETURN_OK : RETURN_FAIL;
}
