/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Disk of the native boot screen, drawn with hardware sprites
*/

#include "bootdisk.h"

#define WAIT_FRAMES     64      /* below the drive */
#define INSIDE_FRAMES   64      /* in the drive, once all of it is in */
#define CYCLE           (WAIT_FRAMES + BOOTDISK_RISE + INSIDE_FRAMES)

/* Colour 1 outlines, 2 is the body, 3 the shutter and the label. */
const struct BootDiskRect bootdisk_rects[BOOTDISK_RECTS] =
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
 * A sprite shows the lines at the start of its stream, so the lines of the
 * picture from line cut down go there. The lines after them end the
 * streams: those of earlier frames are clear already, and so are the end
 * words.
 */
static void Fill(struct BootDisk *bd, UWORD cut)
{
    UWORD i, y;

    for (i = 0; i < BOOTDISK_SPRITES; i++)
    {
        UWORD *line = bd->streams + i * BOOTDISK_WORDS + 2;
        const UWORD *picture = bd->image[i] + 2 * cut;

        for (y = cut; y < BOOTDISK_HEIGHT; y++)
        {
            *line++ = *picture++;
            *line++ = *picture++;
        }
        for (y = bd->cut; y < cut; y++)
        {
            *line++ = 0;
            *line++ = 0;
        }
    }
    bd->cut = cut;
}

void bootdisk_Init(struct BootDisk *bd, UWORD *streams)
{
    const struct BootDiskRect *r;
    UWORD x, y;

    /* The first rectangle covers the disk: every pixel is drawn. */
    for (r = bootdisk_rects; r < bootdisk_rects + BOOTDISK_RECTS; r++)
    {
        for (y = r->y0; y <= r->y1; y++)
        {
            for (x = r->x0; x <= r->x1; x++)
            {
                UWORD *w = &bd->image[x >> 4][2 * y];
                UWORD bit = 0x8000 >> (x & 15);

                w[0] = (r->colour & 1) ? w[0] | bit : w[0] & ~bit;
                w[1] = (r->colour & 2) ? w[1] | bit : w[1] & ~bit;
            }
        }
    }

    bd->streams = streams;
    bd->tick = 0;
    bd->cut = 0;
    Fill(bd, 0);
}

BOOL bootdisk_Animate(struct BootDisk *bd)
{
    UWORD tick = bd->tick, rise = 0, cut = 0, i;

    if (++bd->tick == CYCLE)
        bd->tick = 0;

    if (tick >= WAIT_FRAMES)
        rise = tick - WAIT_FRAMES + 1;
    if (rise > BOOTDISK_RISE)
        rise = BOOTDISK_RISE;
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
                           cut - rise, BOOTDISK_HEIGHT - cut);

    if (tick < WAIT_FRAMES + BOOTDISK_RISE)
    {
        if (cut != bd->cut)
            Fill(bd, cut);
    }
    else if (bd->cut)
    {
        /* Out of sight since the frame before: put the disk back. */
        Fill(bd, 0);
    }

    return cut == BOOTDISK_HEIGHT;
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
