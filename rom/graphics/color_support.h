/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#ifndef GRAPHICS_COLOR_SUPPORT_H
#define GRAPHICS_COLOR_SUPPORT_H

#include <graphics/view.h>

/* Store the significant byte of each RGB32 component. Preserve the
 * non-color bits of the high word and allow maps without low bits. */
static inline void color_set(struct ColorMap *cm, ULONG n, UBYTE r, UBYTE g, UBYTE b)
{
    if (cm && n < cm->Count) {
        cm->ColorTable[n] = (cm->ColorTable[n] & 0xf000) |
                            ((r & 0xf0) << 4) | (g & 0xf0) | (b >> 4);
        if (cm->Type > COLORMAP_TYPE_V1_2)
            cm->LowColorBits[n] = ((r & 15) << 8) | ((g & 15) << 4) | (b & 15);
    }
}

#endif
