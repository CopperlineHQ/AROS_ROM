/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <exec/memory.h>
#include <proto/exec.h>
#include <dos/dos.h>
#include <dos/doshunks.h>
#include "dos_platform.h"

static ULONG allocationSize(ULONG words)
{
    ULONG bytes = AROS_SEG_MEMSIZE4LEN((words & 0xFFFFFF) * 4);
    return (bytes + MEM_BLOCKMASK) & ~MEM_BLOCKMASK;
}

/* Model the largest non-Chip block on small split-memory machines.
 * Compare file order with taking the largest fitting flexible hunk
 * first. A large hunk can displace several smaller ones, so change
 * order only if the second layout should use less Chip RAM overall. */
LONG dos_PreferredHunk(const ULONG *sizes, ULONG count)
{
    ULONG space, remaining, largest = 0;
    LONG candidate = -1;

    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024)
        return -1;

    space = AvailMem(MEMF_FAST | MEMF_LARGEST);
    if (!space)
        return -1;

    remaining = space;
    for (ULONG i = 0; i < count; ++i)
    {
        ULONG words = AROS_BE2LONG(sizes[i]);
        /* Leave explicit Fast and extended attributes in file order. */
        if (words & HUNKF_FAST)
            return -1;
        if (words & HUNKF_CHIP)
            continue;
        ULONG bytes = allocationSize(words);
        if (bytes <= space && bytes > largest)
        {
            largest = bytes;
            candidate = bytes > remaining ? (LONG)i : -1;
        }
        if (bytes <= remaining)
            remaining -= bytes;
    }

    if (candidate < 0)
        return -1;
    space -= largest;
    for (ULONG i = 0; i < count; ++i)
    {
        ULONG words = AROS_BE2LONG(sizes[i]);
        if (i != candidate && !(words & HUNKF_CHIP))
        {
            ULONG bytes = allocationSize(words);
            if (bytes <= space)
                space -= bytes;
        }
    }
    return space < remaining ? candidate : -1;
}
