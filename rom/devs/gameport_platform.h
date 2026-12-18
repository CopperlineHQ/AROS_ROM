/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GAMEPORT_PLATFORM_H
#define GAMEPORT_PLATFORM_H

static inline BOOL ReadPlatformJoystick(ULONG unit, WORD *x, WORD *y, UBYTE *buttons)
{
    return FALSE;
}

#endif
