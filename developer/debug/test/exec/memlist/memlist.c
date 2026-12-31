/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exec's MemList must describe RAM only, as it does under Kickstart.
    Trackloaders walk the list for memory to load into, taking a header
    that is not chip RAM as fast RAM. A header for the Kickstart ROM sends
    them into ROM, where their code and stacks are lost.
*/

#include <aros/debug.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>

/* The Amiga Kickstart ROM and its extended ROM bank. */
static const struct
{
    IPTR lower, upper;
} romareas[] =
{
    { 0x00f80000, 0x01000000 },
    { 0x00e00000, 0x00e80000 },
};

#define NUM_ROMAREAS (sizeof(romareas) / sizeof(romareas[0]))

int main(void)
{
    struct MemHeader *mh;
    ULONG failures = 0, headers = 0, i;
    IPTR total, chip, fast;
    IPTR chipEnd = SysBase->MaxLocMem;
    IPTR slowEnd = (IPTR)SysBase->MaxExtMem;

    /* Keep room for low-memory boot and application allocations even
     * when Exec must report an alert with no working allocator. */
    if (SysBase->LibNode.lib_PosSize > 1280)
    {
        bug("EXEC MEMLIST FAIL: Exec positive size %lu exceeds 1280 bytes\n",
            (ULONG)SysBase->LibNode.lib_PosSize);
        failures++;
    }

    Forbid();
    ForeachNode(&SysBase->MemList, mh)
    {
        IPTR lower = (IPTR)mh->mh_Lower, upper = (IPTR)mh->mh_Upper;

        headers++;

        for (i = 0; i < NUM_ROMAREAS; i++)
        {
            if (lower < romareas[i].upper && upper > romareas[i].lower)
            {
                bug("EXEC MEMLIST FAIL: '%s' %08lx-%08lx covers ROM at %08lx\n",
                    mh->mh_Node.ln_Name ? mh->mh_Node.ln_Name : "",
                    lower, upper, romareas[i].lower);
                failures++;
            }
        }

        if (!(mh->mh_Attributes & (MEMF_CHIP | MEMF_FAST)))
        {
            bug("EXEC MEMLIST FAIL: '%s' %08lx-%08lx is neither chip nor fast RAM"
                " (attributes %04lx)\n",
                mh->mh_Node.ln_Name ? mh->mh_Node.ln_Name : "",
                lower, upper, (ULONG)mh->mh_Attributes);
            failures++;
        }
    }
    Permit();

    for (i = 0; i < NUM_ROMAREAS; i++)
    {
        ULONG type = TypeOfMem((APTR)romareas[i].lower);

        if (type)
        {
            bug("EXEC MEMLIST FAIL: TypeOfMem(%08lx) is %08lx, not 0\n",
                romareas[i].lower, type);
            failures++;
        }
    }

    /* The last byte below MaxLocMem must be Chip RAM. The next byte
     * can be Fast RAM on an expanded A1200, but never Chip RAM. */
    if (!chipEnd || !(TypeOfMem((APTR)(chipEnd - 1)) & MEMF_CHIP) ||
        (TypeOfMem((APTR)chipEnd) & MEMF_CHIP))
    {
        bug("EXEC MEMLIST FAIL: MaxLocMem %08lx is not the end of Chip RAM\n", chipEnd);
        failures++;
    }

    /* Only the Slow RAM window at $c00000 contributes to MaxExtMem.
     * Probe past the bank header, which Kickstart excludes from TypeOfMem. */
    if (TypeOfMem((APTR)0x00c01000) & MEMF_FAST)
    {
        if (slowEnd <= 0x00c00000 || slowEnd > 0x00dc0000 ||
            !(TypeOfMem((APTR)(slowEnd - 1)) & MEMF_FAST) ||
            (TypeOfMem((APTR)slowEnd) & MEMF_FAST))
        {
            bug("EXEC MEMLIST FAIL: MaxExtMem %08lx is not the end of Slow RAM\n", slowEnd);
            failures++;
        }
    }
    else if (slowEnd)
    {
        bug("EXEC MEMLIST FAIL: MaxExtMem %08lx without Slow RAM\n", slowEnd);
        failures++;
    }

    /* The total is all RAM, so it is the chip total plus the fast total. */
    total = AvailMem(MEMF_ANY | MEMF_TOTAL);
    chip = AvailMem(MEMF_CHIP | MEMF_TOTAL);
    fast = AvailMem(MEMF_FAST | MEMF_TOTAL);
    if (total != chip + fast)
    {
        bug("EXEC MEMLIST FAIL: total %lu bytes, but chip %lu + fast %lu\n",
            total, chip, fast);
        failures++;
    }

    bug("EXEC MEMLIST TEST: %lu header(s), total %lu bytes, %lu failure(s)\n",
        headers, total, failures);

    return failures ? 20 : 0;
}
