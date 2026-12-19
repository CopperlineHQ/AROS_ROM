/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exercise the native DOS reservations with real Exec memory and stack
    swaps. Run on a 2 MiB Amiga without MungWall. Optionally pass the
    original CD32 Loader path to check recognition after LoadSeg relocation.
    No game code is executed.
*/

#include <aros/debug.h>
#include <proto/dos.h>
#include "commandguard.c"  /* Exercise guardedStack independently of the fingerprint. */

#define STACK_BYTES 8192
#define FILE_TOKEN ((BPTR)42)

static UBYTE *packed;
static int checks, failures;

static void check(BOOL condition, CONST_STRPTR what)
{
    checks++;
    if (!condition)
    {
        failures++;
        bug("COMMAND GUARD FAIL: %s\n", what);
    }
}

static BOOL available(APTR addr, ULONG size)
{
    APTR p = AllocAbs(size, addr);
    if (p)
        FreeMem(p, size);
    return p != NULL;
}

static IPTR readTests(void)
{
    UBYTE *dest = packed + 417152;
    UBYTE *end = packed + 606672;

    check(!DOS_ALLOW_READ(FILE_TOKEN, dest, 189523),
          "refuse the read when its three-byte overrun would hit owned memory");
    FreeMem(end, 8);
    check(DOS_ALLOW_READ(FILE_TOKEN + 1, dest, 189523) &&
          DOS_ALLOW_READ(FILE_TOKEN, dest - 8, 189523) &&
          DOS_ALLOW_READ(FILE_TOKEN, dest, 189520) && available(end, 8),
          "unrelated requests leave the adjacent block available");
    check(DOS_ALLOW_READ(FILE_TOKEN, dest, 189523) && !available(end, 8),
          "reserve the bytes beyond the packed data allocation");
    check(DOS_ALLOW_READ(FILE_TOKEN, dest, 189523),
          "a retry can reuse the same reservation");
    return 42;
}

static void checkLoader(CONST_STRPTR path)
{
    BPTR seg = LoadSeg(path);
    UBYTE *stack;
    ULONG before;

    check(seg != BNULL, "load supplied executable");
    if (!seg)
        return;

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    stack = dos_AllocCommandStack(seg, STACK_BYTES);
    /* If the adjacent area is occupied, the recognized command must
     * refuse to launch. A false negative would allocate just the stack. */
    check(!stack || before - AvailMem(MEMF_PUBLIC) >= STACK_BYTES + 20736,
          "original loader never runs without its workspace");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    check(AvailMem(MEMF_PUBLIC) == before, "loader command allocations reclaimed");
    Permit();
    UnLoadSeg(seg);
}

int main(int argc, char **argv)
{
    struct StackSwapStruct swap;
    struct StackSwapArgs args = {0};
    struct AROSSegment *seg;
    UBYTE *code, *end, *stack;
    ULONG before;
    const ULONG segmentBytes = AROS_SEG_MEMSIZE4LEN(23168);

    if (argc > 1)
        checkLoader(argv[1]);

    seg = AllocMem(segmentBytes + 20736, MEMF_CHIP | MEMF_CLEAR);
    packed = AllocMem(606672 + 8, MEMF_CHIP);
    if (!seg || !packed)
    {
        if (seg)
            FreeMem(seg, segmentBytes + 20736);
        if (packed)
            FreeMem(packed, 606672 + 8);
        return RETURN_FAIL;
    }

    seg->seg_Size = segmentBytes;
    code = (UBYTE *)seg->seg_Data;
    end = code + 23168;
    *(UWORD *)code = 0x41fa;
    *(ULONG *)(code + 0x33a6) = (IPTR)packed;
    *(ULONG *)(code + 0x33aa) = 606672;
    *(BPTR *)(code + 0x33b2) = FILE_TOKEN;

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    stack = dos_AllocCommandStack(MKBADDR(AROS_SEG_TOLINK(seg)), STACK_BYTES);
    check(stack && before - AvailMem(MEMF_PUBLIC) == STACK_BYTES,
          "same size and first instruction do not identify the game");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    check(AvailMem(MEMF_PUBLIC) == before, "ordinary command releases only its stack");

    stack = guardedStack(code, STACK_BYTES);
    check(!stack && AvailMem(MEMF_PUBLIC) == before, "refuse occupied decoder workspace");
    FreeMem(end, 20736);
    before = AvailMem(MEMF_PUBLIC);
    check(!guardedStack(code, 0) && AvailMem(MEMF_PUBLIC) == before &&
          available(end, 20736), "failed stack allocation releases the workspace");

    stack = guardedStack(code, STACK_BYTES);
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    check(stack && AvailMem(MEMF_PUBLIC) == before && available(end, 20736),
          "early return before a packed read releases the workspace");

    stack = guardedStack(code, STACK_BYTES);
    check(stack && !available(end, 20736), "workspace remains reserved while command runs");
    if (stack)
    {
        check(DOS_ALLOW_READ(FILE_TOKEN, packed + 417152, 189523),
              "a different stack of the same task is unaffected");
        swap.stk_Lower = stack;
        swap.stk_Pointer = swap.stk_Upper = stack + STACK_BYTES;
        check(NewStackSwap(&swap, readTests, &args) == 42, "command returned normally");
        dos_FreeCommandStack(stack, STACK_BYTES);
        check(available(end, 20736) && available(packed + 606672, 8),
              "both reservations are reusable after return");
        check(AvailMem(MEMF_PUBLIC) == before + 8, "no command memory leaked");
    }
    else
        FreeMem(packed + 606672, 8);
    Permit();

    FreeMem(packed, 606672);
    FreeMem(seg, segmentBytes);
    bug("COMMAND GUARD TEST: %ld checks, %ld failures\n", (LONG)checks, (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
