/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on a native Amiga ROM boot. Legacy RAM utilities such as the
    MemClear shipped with Humans 3 walk NT_MEMORY nodes directly.
*/

#include <aros/debug.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include "romversion.h"

static BOOL visibleAsRAM(APTR address)
{
    struct MemHeader *mh;

    ForeachNode(&SysBase->MemList, mh)
    {
        if (mh->mh_Node.ln_Type == NT_MEMORY &&
            address >= mh->mh_Lower && address < mh->mh_Upper)
            return TRUE;
    }
    return FALSE;
}

int main(void)
{
    APTR chip = AllocMem(8, MEMF_CHIP);
    APTR mainROM = (APTR)0x00f80000;
    APTR extROM = (APTR)0x00e00000;
    const UWORD *header = mainROM;
    BOOL ram, mainVisible, extVisible, unmapped, version;

    if (!chip)
        return 20;

    /* Probe the ranges without touching the free lists or ROM contents. */
    Forbid();
    ram = visibleAsRAM(chip);
    mainVisible = visibleAsRAM(mainROM);
    extVisible = visibleAsRAM(extROM);
    Permit();
    FreeMem(chip, 8);

    unmapped = TypeOfMem(mainROM) == 0 &&
               TypeOfMem((APTR)0x00ffffff) == 0 &&
               TypeOfMem(extROM) == 0 &&
               TypeOfMem((APTR)0x00e7ffff) == 0;
    bug("ROM REGIONS TEST: RAM walk sees chip %ld, main ROM %ld, ext ROM %ld, ROM excluded by TypeOfMem %ld\n",
        (LONG)ram, (LONG)mainVisible, (LONG)extVisible, (LONG)unmapped);
    /* Both version pairs in the linked image must track romversion.h. */
    version = header[6] == ROM_VERSION && header[7] == ROM_REVISION &&
              header[8] == ROM_VERSION && header[9] == ROM_REVISION;
    bug("ROM HEADER TEST: %lu.%lu and %lu.%lu, expected %lu.%lu\n",
        (ULONG)header[6], (ULONG)header[7], (ULONG)header[8], (ULONG)header[9],
        (ULONG)ROM_VERSION, (ULONG)ROM_REVISION);
    return ram && !mainVisible && !extVisible && unmapped && version ? 0 : 20;
}
