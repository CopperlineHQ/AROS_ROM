/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/*
 * Boot a PAL CD32 with a pad on each connector. After JOYPORTS READY,
 * hold Left + Blue on the first pad and Right + Red on the second for
 * one second, then release both within the six-second sampling window.
 */
#include <aros/debug.h>
#include <libraries/lowlevel.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/lowlevel.h>

struct Library *LowLevelBase;

static unsigned int failures;

static void check(BOOL condition, CONST_STRPTR message)
{
    if (!condition)
    {
        bug("JOYPORTS FAIL: %s\n", message);
        failures++;
    }
}

/* The Speris Legacy keeps its player pointer in A1 while polling port 1.
 * Observe the public vector directly, and never write through a bad A1. */
static BOOL idlePadPreservesPointer(void)
{
    ULONG player;
    register ULONG state __asm("d0") = 1;
    register APTR pointer __asm("a1") = &player;
    register struct Library *base __asm("a6") = LowLevelBase;

    __asm volatile("jsr %2@(-30)"
        : "+r"(state), "+r"(pointer) : "r"(base) : "d1", "a0", "cc", "memory");

    return pointer == &player && state == JP_TYPE_GAMECTLR;
}

int main(void)
{
    const ULONG first = JP_TYPE_GAMECTLR | JPF_JOY_LEFT | JPF_BUTTON_BLUE;
    const ULONG second = JP_TYPE_GAMECTLR | JPF_JOY_RIGHT | JPF_BUTTON_RED;
    BOOL pressed = FALSE, released = FALSE, unavailable = TRUE;
    unsigned int i;

    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    if (!LowLevelBase)
        return RETURN_FAIL;

    ReadJoyPort(2); /* The CD32 ROM may answer its first probe. */
    check(idlePadPreservesPointer(), "ReadJoyPort returns the idle pad and preserves A1");
    bug("JOYPORTS READY\n");
    for (i = 0; i < 300; i++)
    {
        ULONG left = ReadJoyPort(0);
        ULONG right = ReadJoyPort(3);

        if (ReadJoyPort(2) != JP_TYPE_NOTAVAIL)
            unavailable = FALSE;
        if (left == first && right == second)
            pressed = TRUE;
        if (pressed && left == JP_TYPE_GAMECTLR && right == JP_TYPE_GAMECTLR)
        {
            released = TRUE;
            break;
        }
        Delay(1);
    }
    check(unavailable, "port 2 does not duplicate the first pad");
    check(pressed, "ports 0 and 3 report distinct pad directions and buttons");
    check(released, "both pads return to idle after release");
    check(ReadJoyPort(0) == JP_TYPE_GAMECTLR, "first pad remains available");
    check(ReadJoyPort(1) == JP_TYPE_GAMECTLR, "second pad remains available");
    check(ReadJoyPort(4) == JP_TYPE_NOTAVAIL, "reject port 4");
    check(ReadJoyPort(~0UL) == JP_TYPE_NOTAVAIL, "reject out-of-range port");

    CloseLibrary(LowLevelBase);
    bug("JOYPORTS TEST: %lu failures\n", (ULONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
