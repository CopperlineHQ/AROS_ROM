/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Disks of the native boot screen, drawn with hardware sprites
*/

#include "bootdisk.h"

#define WAIT_FRAMES     64      /* below the drive */
#define INSIDE_FRAMES   64      /* in the drive, once all of it is in */

static const UBYTE height[BOOTDISK_KINDS] =
{
    BOOTDISK_FLOPPY_HEIGHT, BOOTDISK_CD_HEIGHT
};

/* Colour 1 outlines, 2 is the body, 3 the shutter and the label. */
const struct BootDiskRect bootdisk_floppy[BOOTDISK_FLOPPY_RECTS] =
{
    { 1,  0,  0, 63, 47 },
    { 2,  1,  1, 62, 46 },
    /* The top right corner is cut off at 45 degrees. */
    { 0, 59,  0, 63,  0 },
    { 1, 59,  1, 59,  1 },
    { 0, 60,  1, 63,  1 },
    { 1, 60,  2, 60,  2 },
    { 0, 61,  2, 63,  2 },
    { 1, 61,  3, 61,  3 },
    { 0, 62,  3, 63,  3 },
    { 1, 62,  4, 62,  4 },
    { 0, 63,  4, 63,  4 },
    { 1, 15,  1, 48, 13 },
    { 3, 16,  1, 47, 12 },      /* shutter */
    { 1, 32,  3, 39, 10 },
    { 1,  7, 16, 56, 46 },
    { 3,  8, 17, 55, 46 },      /* label */
    { 2, 12, 22, 51, 22 },
    { 2, 12, 26, 51, 26 },
    { 2, 12, 30, 40, 30 },
    { 2,  8, 39, 55, 39 },
    { 2,  8, 41, 55, 43 },
    { 1,  3, 41,  5, 44 },      /* write protect hole */
};

/*
 * Walk the concentric circles from the rim inwards. Coordinates are in
 * half pixels, so the radius in these units is the diameter in pixels.
 * Where silver meets the outline, a half-pixel band of blue gives the
 * partially covered pixels an intermediate shade.
 */
#define RING(colour, diameter)  { (diameter) * (diameter), colour }
static const struct
{
    UWORD limit;
    UBYTE colour;
} cd[] =
{
    RING(1, 64), RING(2, 62), RING(3, 61),   /* rim and silver face */
    RING(2, 27), RING(1, 26), RING(2, 23),   /* hub */
    RING(3, 22), RING(2, 12), RING(1, 11),   /* spindle ring */
    RING(0, 8),                              /* transparent hole */
};
#define CD_RINGS        ((UWORD)(sizeof(cd) / sizeof(cd[0])))

/* Draw each column of a rectangle with a single mask calculation. */
static void Column(UWORD (*image)[2 * BOOTDISK_HEIGHT], UWORD x, UWORD y,
                   UWORD bottom, UWORD colour)
{
    UWORD *w = &image[x >> 4][2 * y];
    UWORD bit = 0x8000 >> (x & 15);

    do
    {
        w[0] = (colour & 1) ? w[0] | bit : w[0] & ~bit;
        w[1] = (colour & 2) ? w[1] | bit : w[1] & ~bit;
        w += 2;
    }
    while (y++ < bottom);
}

static void DrawFloppy(UWORD (*image)[2 * BOOTDISK_HEIGHT])
{
    const struct BootDiskRect *r;
    UWORD x;

    /* The first rectangle covers the disk: every pixel is drawn. */
    for (r = bootdisk_floppy; r < bootdisk_floppy + BOOTDISK_FLOPPY_RECTS; r++)
        for (x = r->x0; x <= r->x1; x++)
            Column(image, x, r->y0, r->y1, r->colour);
}

static void DrawCD(UWORD (*image)[2 * BOOTDISK_HEIGHT])
{
    UWORD x, y, i;

    /* Rings and reflections are symmetric under a half turn. */
    for (y = 0; y < BOOTDISK_CD_HEIGHT / 2; y++)
    {
        WORD dy = 2 * y - (BOOTDISK_CD_HEIGHT - 1);

        for (x = 0; x < BOOTDISK_WIDTH; x++)
        {
            WORD dx = 2 * x - (BOOTDISK_WIDTH - 1);
            WORD diagonal = dx - dy;
            UWORD d = dx * dx + dy * dy, colour = 0;

            for (i = 0; i < CD_RINGS && d < cd[i].limit; i++)
                colour = cd[i].colour;

            /* Keep both reflections on the face, clear of the hub and rim. */
            if (d >= 4 * 13 * 13 && d < 4 * 29 * 29 && diagonal * diagonal < (d >> 3))
                colour = 2;

            Column(image, x, y, y, colour);
            Column(image, BOOTDISK_WIDTH - 1 - x, BOOTDISK_CD_HEIGHT - 1 - y,
                   BOOTDISK_CD_HEIGHT - 1 - y, colour);
        }
    }
}

/*
 * A sprite shows the lines at the start of its stream, so the lines of the
 * picture from line cut down go there. The lines after them end the
 * streams: those left from before are cleared, and the rest are clear.
 */
static void Fill(struct BootDisk *bd, UWORD kind, UWORD cut)
{
    UWORD lines = height[kind] - cut, i, y;

    for (i = 0; i < BOOTDISK_SPRITES; i++)
    {
        UWORD *line = bd->streams + i * BOOTDISK_WORDS + 2;
        const UWORD *picture = bd->image[kind][i] + 2 * cut;

        for (y = 0; y < lines; y++)
        {
            *line++ = *picture++;
            *line++ = *picture++;
        }
        for (; y < bd->lines; y++)
        {
            *line++ = 0;
            *line++ = 0;
        }
    }
    bd->cut = cut;
    bd->lines = lines;
}

void bootdisk_Init(struct BootDisk *bd, UWORD *streams)
{
    DrawFloppy(bd->image[BOOTDISK_FLOPPY]);
    DrawCD(bd->image[BOOTDISK_CD]);

    bd->streams = streams;
    bd->tick = 0;
    bd->kind = BOOTDISK_FLOPPY;
    bd->lines = 0;
    Fill(bd, BOOTDISK_FLOPPY, 0);
}

BOOL bootdisk_Animate(struct BootDisk *bd)
{
    UWORD kind = bd->kind, next = (kind + 1) % BOOTDISK_KINDS;
    UWORD rises = BOOTDISK_GAP + height[kind];    /* a line per frame */
    UWORD tick = bd->tick, rise = 0, cut = 0, i;

    if (++bd->tick == WAIT_FRAMES + rises + INSIDE_FRAMES)
    {
        bd->tick = 0;
        bd->kind = next;
    }

    if (tick >= WAIT_FRAMES)
        rise = tick - WAIT_FRAMES + 1;
    if (rise > rises)
        rise = rises;
    /* The lines that have risen past the slot are in the drive. */
    if (rise > BOOTDISK_GAP)
        cut = rise - BOOTDISK_GAP;

    /*
     * The display reads the control words as the vertical blank ends, and
     * the lines only where the disk is, so the control words go first. If
     * the display still reads the old ones this frame, they start at the
     * slot too and end on a cleared line.
     */
    for (i = 0; i < BOOTDISK_SPRITES; i++)
        bootdisk_SetSprite(bd->streams + i * BOOTDISK_WORDS, &bd->pos[i],
                           cut - rise, height[kind] - cut);

    if (tick < WAIT_FRAMES + rises)
    {
        if (cut != bd->cut)
            Fill(bd, kind, cut);
    }
    else if (bd->cut)
    {
        /* Out of sight since the frame before: the next disk waits. */
        Fill(bd, next, 0);
    }

    return cut == height[kind];
}

/* The boot screen keeps its sprites in the first 512 lines. */
void bootdisk_ReadSprite(struct BootSpritePos *pos, const UWORD *posctl)
{
    pos->hpos = posctl[0] & 0x00ff;
    pos->hctl = posctl[1] & 0x0099;
    pos->vstart = (posctl[0] >> 8) | ((posctl[1] & 0x0004) << 6);
}

void bootdisk_SetSprite(UWORD *posctl, const struct BootSpritePos *pos,
                        WORD offset, UWORD rows)
{
    UWORD vstart = pos->vstart + offset, vstop = vstart + rows;

    if (!rows)
    {
        posctl[0] = posctl[1] = 0;
        return;
    }

    posctl[0] = (vstart << 8) | pos->hpos;
    posctl[1] = (vstop << 8) | ((vstart & 0x100) >> 6) |
                ((vstop & 0x100) >> 7) | pos->hctl;
}
