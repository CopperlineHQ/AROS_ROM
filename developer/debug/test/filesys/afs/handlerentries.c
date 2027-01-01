/* Copyright (C) 2026-2027, The AROS Development Team. All rights reserved. */

/* Inspect the ROM handlers on a fresh boot, before other filesystems load. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <resources/filesysres.h>
#include <string.h>

static BPTR segment(CONST_STRPTR name)
{
    struct Segment *s = FindSegment(name, NULL, TRUE);
    return s && s->seg_UC == CMD_SYSTEM ? s->seg_Seg : BNULL;
}

int main(void)
{
    static const BYTE dos[] = {114, 124, 115, 125, 116, 126, 117, 127};
    static const BYTE mufs[] = {118, 120, 111, 121, 112, 122};
    struct FileSysResource *fsr = OpenResource(FSRNAME);
    struct FileSysEntry *fse;
    ULONG seen = 0, entries = 0, errors = 0;
    BPTR seg;

    if (!fsr)
        return RETURN_FAIL;
    Forbid();
    seg = segment("FastFileSystem");
    if (!seg || seg != segment("FileSystem"))
        errors++;
    ForeachNode(&fsr->fsr_FileSysEntries, fse)
    {
        ULONG id = fse->fse_DosType;
        ULONG flags = FSEF_SEGLIST | FSEF_GLOBALVEC | FSEF_PRIORITY;
        BYTE priority;

        if (fse->fse_SegList != seg)
            continue;
        entries++;
        if (id >= 0x444f5300 && id <= 0x444f5307)
            priority = dos[id & 7];
        else if (id >= 0x6d754600 && id <= 0x6d754605)
            priority = mufs[id & 7];
        else if (!id && fse->fse_Handler)
        {
            CONST_STRPTR name = AROS_BSTR_ADDR(fse->fse_Handler);
            flags |= FSEF_HANDLER;
            if (!strcmp(name, "FastFileSystem"))
                priority = 123;
            else if (!strcmp(name, "FileSystem"))
                priority = 113;
            else
            {
                errors++;
                continue;
            }
        }
        else
        {
            errors++;
            continue;
        }

        ULONG bit = 1UL << (127 - priority);
        if ((seen & bit) || fse->fse_Node.ln_Pri != priority ||
            fse->fse_PatchFlags != flags || fse->fse_GlobalVec != (BPTR)-1)
            errors++;
        seen |= bit;
    }
    Permit();
    if (entries != sizeof(dos) + sizeof(mufs) + 2)
        errors++;
    bug("AFS HANDLERS: %lu entries, %lu failures\n", entries, errors);
    return errors ? RETURN_FAIL : RETURN_OK;
}
