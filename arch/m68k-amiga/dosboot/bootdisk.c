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
    { 3, 16,  1, 47, 12 },      /* shutter */
    { 2, 32,  3, 39, 10 },
    { 3,  8, 17, 55, 46 },      /* label */
    { 2, 12, 22, 51, 22 },
    { 2, 12, 26, 51, 26 },
    { 2, 12, 30, 51, 30 },
    { 1,  3, 41,  5, 44 },      /* write protect hole */
};

/*
 * The CD is the colour inside each of these circles around its middle,
 * from the edge in. The hole in the middle is transparent. Distances are
 * in half pixels, so the limits are four times the squared radius.
 */
#define RING(colour, radius)    { 4 * (radius) * (radius), colour }
static const struct
{
    UWORD limit;
    UBYTE colour;
} cd[] =
{
    RING(1, 32), RING(3, 31),   /* the disc */
    RING(1, 13), RING(2, 12),   /* the hub */
    RING(1, 5), RING(0, 4),     /* the hole */
};
#define CD_RINGS        ((UWORD)(sizeof(cd) / sizeof(cd[0])))
/* Light shines off the disc at the top left and the bottom right. */
#define SHINE_FROM      (4 * 19 * 19)
#define SHINE_TO        (4 * 21 * 21)

static void Plot(UWORD (*image)[2 * BOOTDISK_HEIGHT], UWORD x, UWORD y,
                 UWORD colour)
{
    UWORD *w = &image[x >> 4][2 * y];
    UWORD bit = 0x8000 >> (x & 15);

    w[0] = (colour & 1) ? w[0] | bit : w[0] & ~bit;
    w[1] = (colour & 2) ? w[1] | bit : w[1] & ~bit;
}

static void DrawFloppy(UWORD (*image)[2 * BOOTDISK_HEIGHT])
{
    const struct BootDiskRect *r;
    UWORD x, y;

    /* The first rectangle covers the disk: every pixel is drawn. */
    for (r = bootdisk_floppy; r < bootdisk_floppy + BOOTDISK_FLOPPY_RECTS; r++)
        for (y = r->y0; y <= r->y1; y++)
            for (x = r->x0; x <= r->x1; x++)
                Plot(image, x, y, r->colour);
}

static void DrawCD(UWORD (*image)[2 * BOOTDISK_HEIGHT])
{
    UWORD x, y, i;

    for (y = 0; y < BOOTDISK_CD_HEIGHT; y++)
    {
        WORD dy = 2 * y - (BOOTDISK_CD_HEIGHT - 1);
        WORD ay = dy < 0 ? -dy : dy;

        for (x = 0; x < BOOTDISK_WIDTH; x++)
        {
            WORD dx = 2 * x - (BOOTDISK_WIDTH - 1);
            WORD ax = dx < 0 ? -dx : dx;
            UWORD d = dx * dx + dy * dy, colour = 0;

            for (i = 0; i < CD_RINGS && d < cd[i].limit; i++)
                colour = cd[i].colour;

            /* Across the disc, away from the edges of the quarter */
            if (colour == 3 && d >= SHINE_FROM && d < SHINE_TO &&
                (dx < 0) == (dy < 0) && 3 * ax > ay && 3 * ay > ax)
                colour = 2;

            Plot(image, x, y, colour);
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
