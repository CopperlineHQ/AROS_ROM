/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run as the first command on a CDVDFS boot disc on a stock 2 MiB CD32.
    Avoid startup libraries that would occupy the ranges themselves.
*/
#include <exec/memory.h>
#include <proto/exec.h>

#define BEAVERS_START  ((APTR)0x31200)
#define BEAVERS_LENGTH (0x150000 - 0x31200)
#define F17_START      ((APTR)0x104000)
#define F17_LENGTH     0xf7b38

LONG _start(void)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    APTR beavers, f17;
    const char *message;
    LONG result = 20;

    /* The games run separately. Release each range before testing the next. */
    beavers = AllocAbs(BEAVERS_LENGTH, BEAVERS_START);
    if (beavers)
        FreeMem(beavers, BEAVERS_LENGTH);

    /* F17 reads MNRW here without reserving the RAM first. */
    f17 = AllocAbs(F17_LENGTH, F17_START);
    if (f17)
        FreeMem(f17, F17_LENGTH);

    if (beavers != BEAVERS_START)
        message = "CD placement FAIL Beavers\n";
    else if (f17 != F17_START)
        message = "CD placement FAIL F17\n";
    else
    {
        message = "CD placement PASS\n";
        result = 0;
    }

    while (*message)
        RawPutChar(*message++);
    return result;
}
