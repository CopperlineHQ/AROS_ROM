/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Draw the logo and landscape of the native Amiga boot screen
*/

#define BOOTLOGO_DATA
#include "bootscene.h"

#if BOOTLOGO_CLASSES > 6
#error The logo has more colour classes than its row opcodes can hold
#endif

/* Each run is a solid colour or a strip of the row above. On diagonals,
 * copy the whole bevel from two hires pixels to the left or right. */
static const UBYTE *DecodeRow(const UBYTE *ops, UBYTE *row, const UBYTE *prev)
{
    UBYTE *end = row + BOOTLOGO_WIDTH;

    while (row < end)
    {
        UBYTE op = *ops++;
        UBYTE colour = op >> 4;
        WORD n;

        if (op < 0x60)
            n = (op & 15) + 1;
        else if (op < 0xa0)
            n = (op & 31) + 1;
        else
            n = op - 0xa0 + 1;

        if (n > end - row)
            n = end - row;
        if (colour < 6)
        {
            prev += n;
            while (n--)
                *row++ = colour;
        }
        else
        {
            /* Each scratch row has two clear pixels at either end. */
            const UBYTE *src = prev;
            if (op < 0x80)
                src -= 2;
            else if (op < 0xa0)
                src += 2;
            prev += n;
            while (n--)
                *row++ = *src++;
        }
    }

    return ops;
}

/* The skyline and grid are one-bit silhouettes. The Copper colours them
 * as the beam moves down the screen. */
static void Landscape(UBYTE *planes)
{
    UBYTE *sky = planes + (LINE_Y - LOGO_Y) * SCENE_BPR;
    UBYTE *grid = planes + (HORIZON - LOGO_Y) * SCENE_BPR;
    UWORD seed = 127;
    WORD x, y, i, next = 0;

    /* Eight pixels per tower. Leave their silhouettes clear. */
    for (x = 0; x < SCREEN_WIDTH; x += 8)
    {
        UBYTE *p = sky + x / 8;
        WORD h;

        seed = seed * 251 + 1;
        h = HORIZON - LINE_Y - 2 - (seed >> 12);

        while (h--)
        {
            *p = 0xff;
            p += SCENE_BPR;
        }
    }
    /* A light lands on either sky (pen 3) or a building (pen 2). */
    for (i = 0; i < 100; i++)
    {
        seed = seed * 251 + 1;
        x = seed % SCREEN_WIDTH;
        y = (seed >> 10) * (HORIZON - LINE_Y) / 64;
        sky[SCENE_PLANESIZE + y * SCENE_BPR + x / 8] |= 0x80 >> (x & 7);
    }

    /* Both high planes, together with the sky, give a copper stripe. */
    for (x = X_SCALE * LINE_X / 8; x < X_SCALE * (LINE_X + LINE_WIDTH) / 8; x++)
        sky[SCENE_PLANESIZE + x] = sky[2 * SCENE_PLANESIZE + x] = 0xff;

    /* Increase the pitch two pixels per scan line. Bridge the gap to the
     * next scan line so the steeper diagonals stay connected. */
    for (y = 0; y <= GRID_END - HORIZON; y++, grid += SCENE_BPR)
    {
        WORD pitch = 2 * (16 + y);

        if (y == next)
        {
            for (i = 0; i < SCENE_BPR; i++)
                grid[i] = 0xff;
            next = y * 3 / 2 + 2;
        }
        else
        {
            /* Mirror each ray about the centre of the picture. */
            UBYTE *centre = grid + SCENE_BPR / 2;
            WORD start;

            for (start = i = 0; start < SCREEN_WIDTH / 2; start += pitch, i++)
            {
                for (x = start; x <= start + 2 * i && x < SCREEN_WIDTH / 2; x++)
                {
                    centre[x / 8] |= 0x80 >> (x & 7);
                    centre[-1 - x / 8] |= 1 << (x & 7);
                }
            }
        }
    }
}

ULONG bootlogo_Unpack(UBYTE *planes, UBYTE *scratch)
{
    const UBYTE *ops = bootlogo_map;
    UBYTE *row = scratch + 2;
    UBYTE *prev = row + BOOTLOGO_STRIDE;
    UWORD x, y;

    Landscape(planes);
    for (y = 0; y < BOOTLOGO_HEIGHT; y++, planes += SCENE_BPR)
    {
        UBYTE *swap = prev;
        UBYTE *dst = planes + LOGO_X / 8;
        UBYTE bit = 0x80 >> (LOGO_X & 7);

        ops = DecodeRow(ops, row, prev);
        for (x = 0; x < BOOTLOGO_WIDTH; x++)
        {
            UBYTE pen = row[x];

            if (pen & 1)
                dst[0] |= bit;
            if (pen & 2)
                dst[SCENE_PLANESIZE] |= bit;
            if (pen & 4)
                dst[2 * SCENE_PLANESIZE] |= bit;
            bit >>= 1;
            if (!bit)
            {
                bit = 0x80;
                dst++;
            }
        }
        prev = row;
        row = swap;
    }

    return ops - bootlogo_map;
}

/* The spark sprite is free again below the line. Reuse its DMA stream
 * for two layers of stars drifting to the left. No bitmap writes in the
 * interrupt, and no extra sprite channel or per-frame allocation. */
void bootstars_Init(struct BootStars *stars, const UWORD *spark)
{
    /* Initial positions in pairs of lores pixels, interleaved far/near. */
    static const UBYTE offsets[STAR_COUNT] =
    {
        15, 151, 47, 8, 126, 78, 34, 108, 91, 21, 139, 57, 4, 87, 114, 41, 68, 128
    };
    UWORD i;
    UWORD h = ((spark[0] & 255) << 1) | (spark[1] & 1);

    stars->left = h - (LINE_X - SPARK_HOTX);
    stars->top = (spark[0] >> 8) + STAR_Y - (LINE_Y - SPARK_HOTY);
    stars->frame = 0;
    for (i = 0; i < STAR_COUNT; i++)
        stars->x[i] = 2 * offsets[i];
}

void bootstars_Animate(struct BootStars *stars, UWORD *spark)
{
    UWORD *stream = spark + SPARK_WORDS;
    UWORD i, v = stars->top, frame = stars->frame++;
    UWORD h = stars->left + LINE_X - SPARK_HOTX + (frame & (LINE_WIDTH - 1));

    spark[0] = (spark[0] & 0xff00) | (h >> 1);
    spark[1] = (spark[1] & ~1) | (h & 1);

    /* The star rows precede beam line 256 on both PAL and NTSC. */
    for (i = 0; i < STAR_COUNT; i++, v += 2, stream += 4)
    {
        UWORD x = stars->x[i];
        UWORD pixel = x < DRIVE_X || x >= LORES_WIDTH - DRIVE_X ? 0x8000 : 0;

        /* Sprite 2 has priority over the disk. Leave the centre clear,
         * keeping the chain intact even when the pixel is hidden. */
        h = stars->left + x;
        stream[0] = (v << 8) | (h >> 1);
        stream[1] = ((v + 1) << 8) | (h & 1);
        stream[2] = (i & 1) ? pixel : 0;
        stream[3] = pixel;

        /* Bright stars move every frame, dim stars every other frame. */
        if ((i | frame) & 1)
            stars->x[i] = x ? x - 1 : LORES_WIDTH - 1;
    }
}
