/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GAMEPORT_PLATFORM_H
#define GAMEPORT_PLATFORM_H

#include <hardware/cia.h>
#include <hardware/custom.h>

/* The primary connector is already sampled by the mouse driver. Read the
 * second connector in joystick mode without clocking the CD32 pad or
 * changing the lines owned by lowlevel.library. */
static inline BOOL ReadPlatformJoystick(ULONG unit, WORD *x, WORD *y, UBYTE *buttons)
{
    volatile struct Custom *custom = (volatile struct Custom *)0xdff000;
    volatile struct CIA *cia = (volatile struct CIA *)0xbfe001;
    UWORD joy;

    if (unit != 1)
        return FALSE;

    joy = custom->joy1dat;
    *x = ((joy >> 1) & 1) - ((joy >> 9) & 1);
    joy ^= joy >> 1;
    *y = (joy & 1) - ((joy >> 8) & 1);
    *buttons = (cia->ciapra & 0x80 ? 0 : 1) | (custom->potinp & 0x4000 ? 0 : 2);
    return TRUE;
}

#endif
