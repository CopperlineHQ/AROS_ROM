/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exercise the native DOS reservations with real Exec memory and stack
    swaps. Run on a 2 MiB Amiga without MungWall. Optionally pass the
    Kingpin loader, Total Carnage CD.AM, Syndicate intro and Project-X Main
    to check recognition after LoadSeg relocation. No game code is executed.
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

static BPTR lastSegment(BPTR seg)
{
    while (AROS_SEG_NEXT(seg))
        seg = AROS_SEG_NEXT(seg);
    return seg;
}

static void checkCarnage(CONST_STRPTR path)
{
    BPTR seg = LoadSeg(path), last;
    UBYTE *stack, *code, *buffer;
    ULONG before, original, largest;
    APTR hold;
    BOOL resized;

    check(seg != BNULL, "load Total Carnage fixture");
    if (!seg)
        return;
    code = AROS_SEG_DATA(seg);
    last = lastSegment(seg);
    if (AROS_SEG_DATALEN(seg) != 2824 || AROS_SEG_DATALEN(last) != 460000)
    {
        check(FALSE, "expected Total Carnage loader and sample segment");
        UnLoadSeg(seg);
        return;
    }
    original = *(ULONG *)(code + 0x24);
    buffer = AROS_SEG_DATA(last);
    check(original == (IPTR)buffer, "loader points at the original sample buffer");
    buffer[459999] = 0x5a;

    /* A one-byte difference must prevent recognition. */
    code[2823] ^= 1;
    stack = dos_AllocCommandStack(seg, STACK_BYTES);
    check(stack && *(ULONG *)(code + 0x24) == original &&
          lastSegment(seg) == last, "different executable keeps original buffer");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    code[2823] ^= 1;

    Forbid();
    /* Leave room for an ordinary command stack but not the replacement. */
    largest = AvailMem(MEMF_CHIP | MEMF_LARGEST);
    hold = largest > STACK_BYTES ? AllocMem(largest - STACK_BYTES, MEMF_CHIP) : NULL;
    check(hold && AvailMem(MEMF_CHIP | MEMF_LARGEST) < 480000,
          "constrain free Chip RAM for allocation failure");
    /* Only call the public entry point when the replacement cannot fit.
     * Exec reports the failed AllocMem through the process's IoErr. */
    if (hold && AvailMem(MEMF_CHIP | MEMF_LARGEST) < 480000)
    {
        SetIoErr(0);
        check(RunCommand(seg, STACK_BYTES, "\n", 1) == -1 && IoErr() == ERROR_NO_FREE_STORE,
              "RunCommand reports insufficient memory for the replacement");
    }
    stack = dos_AllocCommandStack(seg, STACK_BYTES);
    check(!stack && lastSegment(seg) == last &&
          *(ULONG *)(code + 0x24) == original,
          "allocation failure preserves original segment");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    if (hold)
        FreeMem(hold, largest - STACK_BYTES);
    before = AvailMem(MEMF_PUBLIC);
    stack = dos_AllocCommandStack(seg, STACK_BYTES);
    last = lastSegment(seg);
    buffer = AROS_SEG_DATA(last);
    resized = stack && AROS_SEG_DATALEN(last) == 480000 &&
              *(ULONG *)(code + 0x24) == (IPTR)buffer;
    check(resized, "recognized loader gets a larger relocated sample buffer");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    if (resized)
    {
        BPTR saved = last;
        check(buffer[459999] == 0x5a && buffer[477059] == 0,
              "growth preserves existing data and clears new storage");
        /* Exercise the decoded end of the sample sequence. */
        buffer[477059] = 0xa5;
        check(TypeOfMem(buffer + 477059) & MEMF_CHIP, "sample tail is Chip RAM");
        stack = dos_AllocCommandStack(seg, STACK_BYTES);
        check(stack && lastSegment(seg) == saved && buffer[477059] == 0xa5,
              "retry preserves resized sample buffer");
        if (stack)
            dos_FreeCommandStack(stack, STACK_BYTES);
        check(before - AvailMem(MEMF_PUBLIC) == 20000,
              "only the declared buffer growth remains");
    }
    Permit();
    check(UnLoadSeg(seg), "release Total Carnage segments");
}

static void checkSamples(CONST_STRPTR path, ULONG firstSize, ULONG lastSize, ULONG clearOffset)
{
    BPTR seg = LoadSeg(path), last;
    UBYTE *code, *end, *stack;
    ULONG before;
    APTR hold;

    check(seg != BNULL, "load sample player");
    if (!seg)
        return;
    last = lastSegment(seg);
    if (AROS_SEG_DATALEN(seg) != firstSize || AROS_SEG_DATALEN(last) != lastSize)
    {
        check(FALSE, "expected player code and Chip RAM buffer");
        UnLoadSeg(seg);
        return;
    }
    code = AROS_SEG_DATA(seg);
    end = (UBYTE *)AROS_SEG_DATA(last) + AROS_SEG_DATALEN(last);

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    hold = AllocAbs(8, end);
    check(hold == end, "reserve the block after the sample buffer");
    if (hold)
    {
        /* Changing the sample clear instruction must disable recognition. */
        code[clearOffset] ^= 1;
        stack = dos_AllocCommandStack(seg, STACK_BYTES);
        check(stack != NULL, "different player can run with an occupied tail");
        if (stack)
            dos_FreeCommandStack(stack, STACK_BYTES);
        code[clearOffset] ^= 1;

        stack = dos_AllocCommandStack(seg, STACK_BYTES);
        check(!stack, "refuse to overwrite another allocation after the samples");
        if (stack)
            dos_FreeCommandStack(stack, STACK_BYTES);
        FreeMem(hold, 8);
    }

    stack = dos_AllocCommandStack(seg, STACK_BYTES);
    check(stack && stack != end && !available(end, 8),
          "reserve sample end separately from the command stack");
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    check(available(end, 8) && AvailMem(MEMF_PUBLIC) == before,
          "return releases the sample end and command stack");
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

    if (argc > 1 && !(argv[1][0] == '-' && !argv[1][1]))
        checkLoader(argv[1]);
    if (argc > 2 && !(argv[2][0] == '-' && !argv[2][1]))
        checkCarnage(argv[2]);
    if (argc > 3 && !(argv[3][0] == '-' && !argv[3][1]))
        checkSamples(argv[3], 20072, 420464, 0x3a8c);
    if (argc > 4)
        checkSamples(argv[4], 0x3900, 0x1d2f0, 0x177e);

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

    stack = guardedStack(end, 20736, STACK_BYTES);
    check(!stack && AvailMem(MEMF_PUBLIC) == before, "refuse occupied decoder workspace");
    FreeMem(end, 20736);
    before = AvailMem(MEMF_PUBLIC);
    check(!guardedStack(end, 20736, 0) && AvailMem(MEMF_PUBLIC) == before &&
          available(end, 20736), "failed stack allocation releases the workspace");

    stack = guardedStack(end, 20736, STACK_BYTES);
    if (stack)
        dos_FreeCommandStack(stack, STACK_BYTES);
    check(stack && AvailMem(MEMF_PUBLIC) == before && available(end, 20736),
          "early return before a packed read releases the workspace");

    stack = guardedStack(end, 20736, STACK_BYTES);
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
