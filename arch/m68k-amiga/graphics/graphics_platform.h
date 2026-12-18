/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GRAPHICS_PLATFORM_H
#define GRAPHICS_PLATFORM_H

#include <graphics/modeid.h>
#include "resident_policy.h"
#include "viewport_order.h"

/* A machine may publish only one video standard. For BestModeIDA's
 * source dimensions, keep the resolution and use the local standard. */
static inline ULONG AlternateSourceMode(ULONG mode)
{
    ULONG monitor = mode & MONITOR_ID_MASK;

    if (monitor == NTSC_MONITOR_ID || monitor == PAL_MONITOR_ID)
        return mode & ~MONITOR_ID_MASK;
    return INVALID_ID;
}

static inline BOOL UsePlanarSprite(ULONG width, ULONG height, ULONG depth)
{
    /* The chipset can consume these sprite sizes without expanding
     * every frame of a sprite sheet to a separate LUT8 bitmap. */
    return (width == 16 || width == 32 || width == 64) &&
           height > 0 && height <= 0xffff && depth > 0 && depth <= 8;
}

static inline BOOL DeferSoftwareDisplay(struct GfxBase *GfxBase)
{
    return OpenResource(DEFERRED_RESIDENT_RESOURCE) != NULL;
}

#endif
