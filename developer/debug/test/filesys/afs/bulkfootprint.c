/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exercise the AFS bulk buffer allocation with a floppy volume geometry
    and account for its reservation and release in the Exec heap.
*/

#include <aros/debug.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include "volumes.h"

int main(void)
{
    struct Volume volume = {0};
    IPTR before, after, restored;
    BOOL small, allocated;

    volume.SizeBlock = 128;
    volume.numbuffers = 10;
    small = AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024;

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    allocated = initBulkBuffer(NULL, &volume);
    after = AvailMem(MEMF_PUBLIC);
    freeBulkBuffer(NULL, &volume);
    restored = AvailMem(MEMF_PUBLIC);
    Permit();

    bug("AFS BULK FOOTPRINT: %ld bytes; reclaimed %ld\n",
        (long)(before - after), (long)(restored - after));
    if (restored != before)
        return RETURN_FAIL;
    if (small)
        return !allocated && before == after ? RETURN_OK : RETURN_FAIL;
    return allocated && before - after >= 5120 ? RETURN_OK : RETURN_FAIL;
}
