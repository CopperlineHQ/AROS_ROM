#ifndef BOOTDISK_H
#define BOOTDISK_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Disks of the native boot screen, drawn with hardware sprites
*/

#include <exec/types.h>

/*
 * The disk is four three-colour sprites side by side. It waits below the
 * drive, slides up into the slot, a line per frame, and stays in while the
 * drive light is on. Then the other disk waits below the drive: a floppy
 * disk, which goes in shutter first, and a CD take turns.
 */
enum
{
    BOOTDISK_FLOPPY,
    BOOTDISK_CD,
    BOOTDISK_KINDS
};

#define BOOTDISK_WIDTH          64
#define BOOTDISK_FLOPPY_HEIGHT  48
#define BOOTDISK_CD_HEIGHT      64
#define BOOTDISK_HEIGHT         64      /* the taller disk's */
#define BOOTDISK_SPRITES        (BOOTDISK_WIDTH / 16)
/* A sprite's DMA stream: control words, two words per line, end words */
#define BOOTDISK_WORDS          (2 + 2 * BOOTDISK_HEIGHT + 2)
/*
 * A disk waits this many lines below the line where the slot swallows it,
 * with its top where the sprites were placed.
 */
#define BOOTDISK_GAP            14

/* A rectangle of the picture, corners included */
struct BootDiskRect
{
    UBYTE colour, x0, y0, x1, y1;
};

/*
 * The floppy disk's picture in sprite colours, also for the playfield.
 * Colour 0 is transparent: the cut corner.
 */
#define BOOTDISK_FLOPPY_RECTS   18
extern const struct BootDiskRect bootdisk_floppy[BOOTDISK_FLOPPY_RECTS];

/* The position bits of a sprite's control words */
struct BootSpritePos
{
    UWORD hpos;             /* the horizontal bits of the first word */
    UWORD hctl;             /* those of the second word */
    UWORD vstart;           /* the first line */
};

struct BootDisk
{
    UWORD                *streams;  /* chip RAM, BOOTDISK_SPRITES streams */
    struct BootSpritePos  pos[BOOTDISK_SPRITES];    /* while waiting */
    UWORD                 tick;
    UWORD                 kind;     /* the disk going in */
    UWORD                 cut;      /* its lines left out of the streams */
    UWORD                 lines;    /* the picture lines in the streams */
    UWORD                 image[BOOTDISK_KINDS][BOOTDISK_SPRITES]
                               [2 * BOOTDISK_HEIGHT];
};

/*
 * Draw the disks, and put the floppy disk, which goes in first, into the
 * image lines of streams: BOOTDISK_SPRITES zeroed DMA streams of
 * BOOTDISK_WORDS words, one after another. Their control words are left
 * for the caller: place the sprites for the floppy disk and fill in bd->pos
 * before the first frame.
 */
void bootdisk_Init(struct BootDisk *bd, UWORD *streams);

/*
 * Move the disk on by a frame. Call this once per vertical blank, before
 * the display starts. Returns TRUE while the drive light is on.
 */
BOOL bootdisk_Animate(struct BootDisk *bd);

/* Read the position of a sprite from its control words. */
void bootdisk_ReadSprite(struct BootSpritePos *pos, const UWORD *posctl);

/*
 * Show rows lines of a sprite from line pos->vstart + offset, or nothing
 * when rows is 0, by writing its control words.
 */
void bootdisk_SetSprite(UWORD *posctl, const struct BootSpritePos *pos,
                        WORD offset, UWORD rows);

#endif /* BOOTDISK_H */
