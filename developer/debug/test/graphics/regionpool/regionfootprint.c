/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/regions.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#define REGION_COUNT 21
#define MAX_REGION_GROWTH 1024

int main(void)
{
    struct Region *regions[REGION_COUNT] = {0};
    struct Rectangle point = {0, 0, 0, 0};
    IPTR before, after, previous, current, largest = 0;
    ULONG i, failures = 0;

    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024)
    {
        bug("REGION FOOTPRINT SKIP: requires at most 1 MiB public RAM\n");
        return 5;
    }

    for (i = 0; i < REGION_COUNT; ++i)
    {
        regions[i] = NewRegion();
        if (!regions[i])
        {
            failures++;
            goto cleanup;
        }
    }

    Forbid();
    before = previous = AvailMem(MEMF_PUBLIC);

    /* Keep more regions live than one normal-sized pool has chunks, even
     * if some of those chunks were free before the test began. */
    for (i = 0; i < REGION_COUNT; ++i)
    {
        if (!OrRectRegion(regions[i], &point) ||
            !regions[i]->RegionRectangle ||
            regions[i]->bounds.MaxX != 0 || regions[i]->bounds.MaxY != 0)
        {
            failures++;
            break;
        }
        current = AvailMem(MEMF_PUBLIC);
        if (previous > current && previous - current > largest)
            largest = previous - current;
        previous = current;
    }

    for (i = 0; i < REGION_COUNT; ++i)
        ClearRegion(regions[i]);
    after = AvailMem(MEMF_PUBLIC);
    Permit();

    if (largest == 0 || largest > MAX_REGION_GROWTH || after < before)
        failures++;
    bug("REGION FOOTPRINT: largest reservation %lu, free before %lu after %lu\n",
        (ULONG)largest, (ULONG)before, (ULONG)after);

cleanup:
    for (i = 0; i < REGION_COUNT; ++i)
        if (regions[i])
            DisposeRegion(regions[i]);
    bug("REGION FOOTPRINT TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
