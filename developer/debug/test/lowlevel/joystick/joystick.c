/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Tap fire without moving, then move right with fire and release both.
 * By default test connector 1. Pass "1" for the second connector. */
#include <aros/debug.h>
#include <libraries/lowlevel.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/lowlevel.h>

struct Library *LowLevelBase;

int main(int argc, char **argv)
{
    ULONG initial, state = 0, i;
    ULONG port = argc > 1 && argv[1][0] == '1' ? 1 : 0;
    BOOL fire = FALSE, idle = FALSE;
    BOOL pressed = FALSE, released = FALSE;
    unsigned failures = 0;

    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    if (!LowLevelBase)
        return RETURN_FAIL;
    initial = ReadJoyPort(port);
    if (initial != JP_TYPE_UNKNOWN || ReadJoyPort(port) != JP_TYPE_UNKNOWN)
        failures++;
    bug("LOWLEVEL JOYSTICK READY: initial %08lx\n", initial);
    for (i = 0; i < 400; i++)
    {
        state = ReadJoyPort(port);
        if (!pressed && state == (JP_TYPE_UNKNOWN | JPF_BUTTON_RED))
            fire = TRUE;
        if (fire && !pressed && state == JP_TYPE_UNKNOWN)
            idle = TRUE;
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
    bug("LOWLEVEL JOYSTICK: port %lu fire before motion %ld, release %ld\n",
        port, (LONG)fire, (LONG)idle);
    if (!fire || !idle || !pressed || !released)
        failures++;
    bug("LOWLEVEL JOYSTICK TEST: %u failures, pressed %u, released %u, state %08lx\n",
        failures, (unsigned)pressed, (unsigned)released, state);
    CloseLibrary(LowLevelBase);
    return failures ? RETURN_FAIL : RETURN_OK;
}
