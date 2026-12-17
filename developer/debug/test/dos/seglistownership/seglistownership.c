/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/*
 * Run on a native Amiga without MungWall. Check whether the segment is
 * available for allocation after the child exits, without reading freed
 * memory or trying to unload a segment twice.
 */
#include <aros/debug.h>
#include <dos/dostags.h>
#include <proto/arossupport.h>
#include <proto/dos.h>
#include <proto/exec.h>

static volatile BOOL ran;

static LONG child(void)
{
    ran = TRUE;
    return RETURN_OK;
}

static BOOL runChild(BOOL cli, LONG release)
{
    BPTR seg = CreateSegList(child);
    struct TagItem tags[] = {
        { NP_Seglist, (IPTR)seg },
        { NP_Synchronous, TRUE },
        { NP_Cli, cli },
        { release < 0 ? TAG_IGNORE : NP_FreeSeglist, release > 0 },
        { TAG_DONE, 0 }
    };
    APTR base, reclaimed;
    ULONG size;
    BOOL ok;

    if (!seg)
        return FALSE;
    base = AROS_SEG_BASE(seg);
    size = AROS_SEG_SIZE(seg);
    ran = FALSE;
    if (!CreateNewProc(tags))
    {
        UnLoadSeg(seg);
        return FALSE;
    }

    reclaimed = AllocAbs(size, base);
    ok = ran && ((reclaimed != NULL) == (release > 0));
    if (reclaimed)
        FreeMem(reclaimed, size);
    else if (release <= 0)
        UnLoadSeg(seg);
    return ok;
}

int main(void)
{
    LONG cli, release;
    ULONG failures = 0;

    for (cli = 0; cli <= 1; cli++)
        for (release = -1; release <= 1; release++)
            if (!runChild(cli, release))
            {
                bug("SEGLIST OWNERSHIP FAIL: CLI %ld, FreeSeglist %ld (-1 omitted)\n",
                    cli, release);
                failures++;
            }

    bug("SEGLIST OWNERSHIP TEST: 6 checks, %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
