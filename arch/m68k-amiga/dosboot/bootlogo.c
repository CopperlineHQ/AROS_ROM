/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Decoder for the Copperline logo of the native boot screen
*/

#define BOOTLOGO_DATA
#include "bootlogo.h"

#if BOOTLOGO_CLASSES > (1 << BOOTLOGO_PLANES)
#error The logo has more colour classes than its bitplanes can hold
#endif

const UBYTE *bootlogo_DecodeRow(const UBYTE *ops, UBYTE *row)
{
    UWORD x = 0;

    while (x < BOOTLOGO_WIDTH)
    {
        UBYTE op = *ops++;
        UWORD n = (op & 0x80) ? (op & 0x7f) + 1 : (op & 0x0f) + 1;

        if (n > BOOTLOGO_WIDTH - x)
            n = BOOTLOGO_WIDTH - x;

        /* Copying from the row above needs no work: row[] still holds it. */
        if (!(op & 0x80))
        {
            UBYTE class = op >> 4;
            UBYTE *p = row + x;
            UWORD i;

            for (i = 0; i < n; i++)
                *p++ = class;
        }
        x += n;
    }

    return ops;
}

ULONG bootlogo_Unpack(UBYTE *planes, UBYTE *row)
{
    const UBYTE *ops = bootlogo_map;
    UWORD x, y;

    for (y = 0; y < BOOTLOGO_HEIGHT; y++, planes += BOOTLOGO_BPR)
    {
        ops = bootlogo_DecodeRow(ops, row);
        for (x = 0; x < BOOTLOGO_WIDTH; x++)
        {
            UBYTE class = row[x];
            UBYTE bit = 0x80 >> (x & 7);
            UBYTE *dst = planes + (x >> 3);

            for (; class; class >>= 1, dst += BOOTLOGO_PLANESIZE)
                if (class & 1)
                    *dst |= bit;
        }
    }

    return ops - bootlogo_map;
}

UWORD bootlogo_RowColours(const UBYTE **table, UBYTE *pen, UWORD *rgb)
{
    const UBYTE *t = *table ? *table : bootlogo_colours;
    UBYTE mask = *t++;
    UWORD i, n = 0;

    for (i = 0; i < BOOTLOGO_COLOURPENS; i++)
    {
        if (mask & (1 << i))
        {
            pen[n] = BOOTLOGO_FIRSTPEN + i;
            rgb[n++] = (t[0] << 8) | t[1];
            t += 2;
        }
    }
    *table = t;

    return n;
}
