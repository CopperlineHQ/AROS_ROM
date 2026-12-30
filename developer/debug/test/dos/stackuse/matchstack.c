/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run on the Amiga ROM. Use real storage below the budget so a regression
 * reports the high water mark without overwriting neighbouring allocations. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static IPTR match(void)
{
    return MatchPattern("stackcheck", "stackcheck");
}

static BOOL smallStack(void)
{
    enum { size = 4096, budget = 768 };
    UBYTE *mem = AllocMem(size, MEMF_ANY);
    struct StackSwapStruct swap;
    ULONG i;
    IPTR result;

    if (!mem)
        return FALSE;
    memset(mem, 0xa5, size);
    swap.stk_Lower = mem;
    swap.stk_Upper = mem + size;
    swap.stk_Pointer = swap.stk_Upper;
    result = NewStackSwap(&swap, match, NULL);
    for (i = 0; i < size && mem[i] == 0xa5; ++i)
        ;
    FreeMem(mem, size);
    bug("MATCH STACK: %lu bytes\n", size - i);
    return result && size - i <= budget;
}

static BOOL check(CONST_STRPTR raw, CONST_STRPTR input, BOOL expected)
{
    static UBYTE pattern[1024];
    LONG parsed, error;
    BOOL matched;
    int fold;

    for (fold = 0; fold < 2; ++fold)
    {
        parsed = fold ? ParsePatternNoCase(raw, pattern, sizeof(pattern))
                      : ParsePattern(raw, pattern, sizeof(pattern));
        if (parsed < 0)
            return FALSE;
        SetIoErr(ERROR_OBJECT_NOT_FOUND);
        matched = fold ? MatchPatternNoCase(pattern, input)
                       : MatchPattern(pattern, input);
        error = IoErr();
        if (!!matched != !!expected || error)
        {
            bug("MATCH FAIL: %s vs %s fold %ld result %ld error %ld\n",
                raw, input, (LONG)fold, (LONG)matched, error);
            return FALSE;
        }
    }
    return TRUE;
}

int main(void)
{
    static const unsigned counts[] = { 1, 15, 16, 17, 31, 32, 33, 127, 128, 129, 193 };
    char raw[512], *p;
    unsigned i, j;
    ULONG before, after;
    BOOL ok = smallStack();

    ok &= check("", "", TRUE);
    ok &= check("#?.info", "disk.info", TRUE);
    ok &= check("#?.info", "disk.inf", FALSE);
    ok &= check("#(ab|cd)[0-9]?", "abcdab7x", TRUE);
    ok &= check("~(#?.info|vgaonly)", "vgaonly", FALSE);
    ok &= check("~(#?.info|vgaonly)", "pal", TRUE);
    ok &= !MatchPattern("FILE", "file") && MatchPatternNoCase("FILE", "file");

    for (i = 0; i < sizeof(counts) / sizeof(counts[0]); ++i)
    {
        /* The first alternative succeeds with all the others pending.
         * The second needs backtracking through every later alternative. */
        p = raw;
        *p++ = '~';
        *p++ = '(';
        *p++ = 'a';
        for (j = 0; j < counts[i]; ++j)
        {
            *p++ = '|';
            *p++ = j ? 'x' : 'b';
        }
        *p++ = ')';
        *p = 0;
        ok &= check(raw + 1, "a", TRUE);
        ok &= check(raw + 1, "b", TRUE);
        ok &= check(raw + 1, "z", FALSE);
        ok &= check(raw, "a", FALSE);
        ok &= check(raw, "z", TRUE);
    }

    /* No other task can alter the free count between these calls. */
    Forbid();
    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 32; ++i)
        if (!check(raw + 1, "b", TRUE) || !check(raw, "a", FALSE))
        {
            ok = FALSE;
            break;
        }
    after = AvailMem(MEMF_ANY);
    Permit();
    bug("MATCH TEST: %s, delta %ld\n", ok && before == after ? "pass" : "fail",
        (LONG)(before - after));
    return ok && before == after ? RETURN_OK : RETURN_FAIL;
}
