/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A joystick on port 1 starts idle. Move it right and hold red, then
 * release both while this test samples the public lowlevel interface. */
#include <aros/debug.h>
#include <libraries/lowlevel.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/lowlevel.h>

struct Library *LowLevelBase;

int main(void)
{
    ULONG initial, state = 0, i;
    BOOL pressed = FALSE, released = FALSE;
    unsigned failures = 0;

    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    if (!LowLevelBase)
        return RETURN_FAIL;
    initial = ReadJoyPort(0);
    if (initial != JP_TYPE_UNKNOWN || ReadJoyPort(0) != JP_TYPE_UNKNOWN)
        failures++;
    bug("LOWLEVEL JOYSTICK READY: initial %08lx\n", initial);
    for (i = 0; i < 400; i++)
    {
        state = ReadJoyPort(0);
        if ((state & (JP_TYPE_MASK | JPF_JOY_RIGHT | JPF_BUTTON_RED)) ==
            (JP_TYPE_JOYSTK | JPF_JOY_RIGHT | JPF_BUTTON_RED))
            pressed = TRUE;
        if (pressed && state == JP_TYPE_JOYSTK)
        {
            released = TRUE;
            break;
        }
        Delay(1);
    }
    if (!pressed || !released)
        failures++;
    bug("LOWLEVEL JOYSTICK TEST: %u failures, pressed %u, released %u, state %08lx\n",
        failures, (unsigned)pressed, (unsigned)released, state);
    CloseLibrary(LowLevelBase);
    return failures ? RETURN_FAIL : RETURN_OK;
}
