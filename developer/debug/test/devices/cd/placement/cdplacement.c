/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run as the first command on a CDVDFS boot disc on a stock 2 MiB CD32.
    Beavers needs this entire Chip RAM range while its loader and stack
    are live. Avoid startup libraries that would occupy the range themselves.
*/
#include <exec/memory.h>
#include <proto/exec.h>

#define START ((APTR)0x31200)
#define LENGTH (0x150000 - 0x31200)

LONG _start(void)
{
    struct ExecBase *SysBase = *(struct ExecBase **)4;
    APTR block = AllocAbs(LENGTH, START);
    const char *message = block == START ? "CD placement PASS\n" : "CD placement FAIL\n";

    if (block)
        FreeMem(block, LENGTH);
    while (*message)
        RawPutChar(*message++);
    return block == START ? 0 : 20;
}
