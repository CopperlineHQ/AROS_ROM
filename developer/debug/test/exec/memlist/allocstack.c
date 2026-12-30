/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A 68000 caller must be able to obtain and free scratch space without
 * consuming most of a small stack in the allocator itself. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static UBYTE stack[4096] __attribute__((aligned(8)));
static UBYTE *block;
enum { bytes = 6144 };

static IPTR allocate(void)
{
    block = AllocMem(bytes, MEMF_ANY);
    return (IPTR)block;
}

static IPTR release(void)
{
    FreeMem(block, bytes);
    return 0;
}

static ULONG measure(APTR fn)
{
    struct StackSwapStruct swap;
    ULONG i;

    memset(stack, 0xa5, sizeof(stack));
    swap.stk_Lower = stack;
    swap.stk_Upper = stack + sizeof(stack);
    swap.stk_Pointer = swap.stk_Upper;
    NewStackSwap(&swap, fn, NULL);
    for (i = 0; i < sizeof(stack) && stack[i] == 0xa5; ++i)
        ;
    return sizeof(stack) - i;
}

int main(void)
{
    ULONG alloc, freed, before, after, tooLarge;
    BOOL ok;

    Forbid();
    before = AvailMem(MEMF_ANY);
    alloc = measure(allocate);
    if (!block)
    {
        Permit();
        return RETURN_FAIL;
    }
    block[0] = 1;
    block[bytes - 1] = 2;
    freed = measure(release);
    after = AvailMem(MEMF_ANY);
    /* No task can enlarge the largest Chip block during this check. */
    tooLarge = AvailMem(MEMF_CHIP | MEMF_LARGEST) + 8;
    SetIoErr(0);
    block = AllocMem(tooLarge, MEMF_CHIP | MEMF_NO_EXPUNGE);
    ok = !block && IoErr() == ERROR_NO_FREE_STORE;
    if (block)
        FreeMem(block, tooLarge);
    Permit();
    bug("ALLOC STACK: alloc %lu, free %lu, delta %ld, failure handling %s\n",
        alloc, freed, (LONG)(before - after), ok ? "pass" : "fail");
    return alloc <= 272 && freed <= 256 && before == after && ok ? RETURN_OK : RETURN_FAIL;
}
