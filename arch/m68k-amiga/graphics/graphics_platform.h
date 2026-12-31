/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GRAPHICS_PLATFORM_H
#define GRAPHICS_PLATFORM_H

#include <graphics/modeid.h>
#include "resident_policy.h"
#include "viewport_order.h"

/* Dune II presents a 320x200 five-plane display as one 320x1000 plane.
 * It changes BytesPerRow from 200 to 40 for the blit, leaving Rows and
 * the five original plane pointers intact. Limit this interpretation to
 * that layout in local Chip RAM. Never change the caller's bitmap. */
static inline BOOL FlatDisplayLayout(const struct BitMap *bm)
{
    IPTR base = (IPTR)bm->Planes[0];
    ULONG p;

    if (bm->Flags != BMF_STANDARD || bm->Depth != 5 ||
        bm->BytesPerRow != 40 || bm->Rows != 200 ||
        !base || (base & 1) || base >= SysBase->MaxLocMem ||
        SysBase->MaxLocMem - base < 40000)
        return FALSE;

    for (p = 1; p < 5; ++p)
        if ((IPTR)bm->Planes[p] != base + p * 40)
            return FALSE;
    return TRUE;
}

static inline ULONG FlatBlitRows(const struct BitMap *src, const struct BitMap *dst,
    WORD sy, WORD dy, WORD height, UBYTE minterm, UBYTE mask)
{
    if (mask == 1 && minterm == 0xc0 && FlatDisplayLayout(src) &&
        FlatDisplayLayout(dst) && !(sy % 5) && !(dy % 5) && !(height % 5))
        return 1000;
    return 0;
}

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
