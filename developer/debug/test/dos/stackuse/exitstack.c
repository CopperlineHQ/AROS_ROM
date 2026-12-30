/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A native command may use A2 for ordinary data when it calls DOS Exit.
 * The worker started by Workbench 3.1 LoadResource does exactly that. */
#include <aros/debug.h>
#include <proto/arossupport.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static ULONG data[128];

static LONG child(void)
{
    register struct DosLibrary *dos __asm("a6") = DOSBase;
    register APTR object __asm("a2") = &data[64];
    register APTR cursor __asm("a1") = &data[8];
    register LONG rc __asm("d1") = 37;

    __asm volatile("jsr %0@(%c4)"
        : : "a"(dos), "a"(object), "a"(cursor), "d"(rc), "i"(-24 * LIB_VECTSIZE)
        : "d0", "a0", "memory", "cc");
    return RETURN_FAIL;
}

int main(void)
{
    BPTR seg = CreateSegList(child);
    ULONG i;
    LONG rc;

    if (!seg)
        return RETURN_FAIL;
    memset(data, 0xa5, sizeof(data));
    rc = RunCommand(seg, 8192, "\n", 1);
    UnLoadSeg(seg);
    for (i = 0; i < sizeof(data) / sizeof(*data); ++i)
        if (data[i] != 0xa5a5a5a5)
        {
            bug("DOS EXIT FAIL: changed word %lu, rc %ld\n", i, rc);
            return RETURN_FAIL;
        }
    bug("DOS EXIT TEST: data intact, rc %ld\n", rc);
    return rc == 37 ? RETURN_OK : RETURN_FAIL;
}
