#ifndef BOOTSCENE_H
#define BOOTSCENE_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Layout and Copper colours of the native Amiga boot screen
*/

#include "bootlogo.h"
#include "bootdisk.h"

#define SCREEN_WIDTH    640
#define SCREEN_DEPTH    3
#define LAYOUT_HEIGHT   200     /* centred on taller screens */

#define LOGO_X          ((SCREEN_WIDTH - BOOTLOGO_WIDTH) / 2)
#define LOGO_Y          8
/* SimpleSprites still use lores pixels. Keep the drive, disk and spark
 * in those units until drawing the playfield or calling MoveSprite. */
#define X_SCALE         2
#define LORES_WIDTH     (SCREEN_WIDTH / X_SCALE)
#define LINE_X          32
#define LINE_WIDTH      256     /* a power of two: the spark wraps around */
#define LINE_Y          (LOGO_Y + BOOTLOGO_HEIGHT + 6)
#define HORIZON         126
#define GRID_END        167
#define DRIVE_X         (DISK_X - 28)
#define DRIVE_Y         (LINE_Y + 8)
#define SLOT_SWALLOW    9       /* the slot's line that swallows the disk */
#define LED_X           (DRIVE_X + 102) /* inside its window, with a */
#define LED_Y           (DRIVE_Y + 12)  /* margin for sprite alignment */
#define DISK_X          ((LORES_WIDTH - BOOTDISK_WIDTH) / 2)
#define DISK_Y          (DRIVE_Y + SLOT_SWALLOW + BOOTDISK_GAP) /* waiting */
#define SCENE_HEIGHT    (GRID_END + 1 - LOGO_Y)
#define SCENE_BPR       (SCREEN_WIDTH / 8)
#define SCENE_PLANESIZE (SCENE_BPR * SCENE_HEIGHT)
#define TITLE_Y         174
#define CREDIT_Y        (TITLE_Y + 12)

/* Channel 2 can start another image one line after the spark stops.
 * Each star takes one display line and one line for the next control pair. */
#define SPARK_HEIGHT    7
#define SPARK_WORDS     (2 + 2 * SPARK_HEIGHT)
#define SPARK_HOTX      6
#define SPARK_HOTY      3
#define STAR_Y          73
#define STAR_COUNT      18
#define STAR_WORDS      (4 * STAR_COUNT)
struct BootStars
{
    UWORD left, top;    /* beam coordinates of the first star row */
    UWORD x[STAR_COUNT];
    UWORD frame;
};

void bootstars_Init(struct BootStars *stars, const UWORD *spark);
void bootstars_Animate(struct BootStars *stars, UWORD *spark);

/* The skyline and grid share the first bitplane.
 * The second bitplane adds stars in the sky and lights to the towers. */
enum
{
    PEN_BACK, PEN_SKY, PEN_WHITE, PEN_LIGHT, PEN_DARK, PEN_SHADE,
    PEN_TRIM, PEN_COPPER
};

static const UWORD palette[] =
{
    0x001, 0x114, 0xEEF, 0xABD, 0x458, 0x225, 0x679, 0xFB7
};

/* Three bitplanes: graphics.library loads only the first twenty pens.
 * The Copper supplies the remaining sprite colours. Each word waits for
 * a scan line relative to the logo (0xf0yy), or selects a register with
 * the high nibble and supplies an RGB4 colour with the low twelve bits. */
static const UBYTE registers[] =
{
    21, 1, 2, 3, 4, 5, 22, 23, 25, 26, 27, 29, 30, 31
};

#define ROW(y)          (0xf000 | ((y) - LOGO_Y))
#define SKY(rgb)        (0x1000 | (rgb))
/* Change the silver on both halves of a disk on the same scan line. */
#define SILVER(rgb)     (0xa000 | (rgb)), (0xd000 | (rgb))

static const UWORD colours[] =
{
    ROW(LOGO_Y), 0x0f72, 0x6fca, 0x7fff, /* spark and drive light */
    0x8001, 0x936a, 0xb001, 0xc36a, SILVER(0xbef), /* disk */
    BOOTLOGO_COLOURS
    ROW(LINE_Y), SKY(0x001), 0x2eef, 0x3abd, 0x4458, 0x5225,

    /* Dusk, fading from indigo to copper. */
    ROW(70),  SKY(0x002),
    ROW(STAR_Y), 0x69ce, /* cool starlight below the spark */
    ROW(77),  SKY(0x113),
    ROW(83),  SKY(0x114),
    ROW(88),  SKY(0x215),
    ROW(92),  SKY(0x316),
    ROW(95),  SKY(0x427),
    ROW(98),  SKY(0x528), SILVER(0xdef),
    ROW(101), SKY(0x628),
    ROW(104), SKY(0x728),
    ROW(106), SKY(0x828), SILVER(0xfff),
    ROW(108), SKY(0x937),
    ROW(110), SKY(0xa37),
    ROW(112), SKY(0xb46), SILVER(0xedf),
    ROW(114), SKY(0xc46),
    ROW(116), SKY(0xd55),
    ROW(118), SKY(0xe65), SILVER(0xfff),
    ROW(120), SKY(0xf75),
    ROW(122), SKY(0xf96),
    ROW(124), SKY(0xfb8), SILVER(0xffe),

    /* The same pen draws the grid below the horizon. */
    ROW(HORIZON), SKY(0xfea),
    ROW(127), SKY(0xf75),
    ROW(129), SKY(0xc48), SILVER(0xfdc),
    ROW(132), SKY(0x93b),
    ROW(136), SKY(0x63b), SILVER(0xbcf),
    ROW(141), SKY(0x43a), SILVER(0xdef),
    ROW(147), SKY(0x338),
    ROW(153), SKY(0x226), SILVER(0xfff),
    ROW(159), SKY(0x114),
    ROW(164), SKY(0x112)
};

#endif /* BOOTSCENE_H */
