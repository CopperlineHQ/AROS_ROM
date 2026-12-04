/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Native Amiga screen shown while no bootable medium is present
*/

/*
 * In the style of the Kickstart 2.x insert-disk screen: a floppy disk and
 * a CD take turns going into a drive, on a grey background, under the
 * Copperline logo, with the ROM version below. The drive is above the
 * disks, and the floppy disk goes in shutter first. It is a 320 pixel
 * wide, 32 colour screen, so it works on the original chipset.
 *
 * The logo is drawn with six pens; a user Copper list reloads four of them
 * on every row of the logo for the chrome gradient. Hardware sprites spark
 * along the copper line under the logo, slide the disks into the drive and
 * light the drive's light. A vertical blank interrupt moves them, so the
 * boot loop's timing is left alone.
 */

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <graphics/sprite.h>
#include <graphics/view.h>
#include <hardware/intbits.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include "dosboot_intern.h"
#include "romversion.h"
#include "bootlogo.h"
#include "bootdisk.h"

#define STR(x)          #x
#define XSTR(x)         STR(x)
#define VERSION         XSTR(ROM_VERSION) "." XSTR(ROM_REVISION)
#ifdef ADATE
#define TITLE           "Copperline ROM " VERSION " (" ADATE ")"
#else
#define TITLE           "Copperline ROM " VERSION
#endif
#define CREDIT          "Based on AROS"

#define SCREEN_WIDTH    320
#define SCREEN_DEPTH    5
#define LAYOUT_HEIGHT   200     /* centred on taller screens */

#define LOGO_X          ((SCREEN_WIDTH - BOOTLOGO_WIDTH) / 2)
#define LOGO_Y          8
#define LINE_X          32
#define LINE_WIDTH      256     /* a power of two: the spark wraps around */
#define LINE_Y          (LOGO_Y + BOOTLOGO_HEIGHT + 6)
#define DRIVE_X         (DISK_X - 28)
#define DRIVE_Y         (LINE_Y + 8)
#define SLOT_SWALLOW    9       /* the slot's line that swallows the disk */
#define LED_X           (DRIVE_X + 102) /* inside its window, with a */
#define LED_Y           (DRIVE_Y + 12)  /* margin for sprite alignment */
#define DISK_X          ((SCREEN_WIDTH - BOOTDISK_WIDTH) / 2)
#define DISK_Y          (DRIVE_Y + SLOT_SWALLOW + BOOTDISK_GAP) /* waiting */
#define TITLE_Y         (DISK_Y + BOOTDISK_HEIGHT + 10)
#define CREDIT_Y        (TITLE_Y + 12)

/* Pens 2 to 5 are also the logo's, with these colours below the logo */
enum
{
    PEN_BACK, PEN_BLACK, PEN_WHITE, PEN_LIGHT, PEN_DARK, PEN_SHADE,
    PEN_LINE
};

static const UWORD palette[] =
{
    0xAAA, 0x000, 0xFFF, 0xDDD, 0x444, 0x666,
    /* The copper line, from its ends to its middle */
    0x998, 0xA87, 0xB76, 0xC75, 0xD74, 0xE73, 0xF84, 0xFA6,
    0x000, 0x000,   /* unused */
    /* Sprites 0 and 1, the hidden pointer */
    0x000, 0x000, 0x000, 0x000,
    /* Sprites 2 and 3, the spark and the lit drive light */
    0x000, 0xE73, 0xFB8, 0xFFF,
    /* Sprites 4 to 7, the disks */
    0x000, 0x000, 0x444, 0xFFF,
    0x000, 0x000, 0x444, 0xFFF
};

/* The pens of the disk's sprite colours, to draw it without sprites */
static const UBYTE diskpen[] = { PEN_BACK, PEN_BLACK, PEN_DARK, PEN_WHITE };

/* The drive, relative to its top left corner */
static const struct BootDiskRect drive[] =
{
    { PEN_BLACK,   0,  0, 119, 17 },
    { PEN_LIGHT,   1,  1, 118, 16 },
    { PEN_SHADE,   1, 15, 118, 16 },
    { PEN_BLACK,  24,  7,  95, 10 },    /* slot */
    { PEN_DARK,   24, 10,  95, 10 },
    { PEN_BLACK, 100, 11, 111, 14 },    /* light */
    { PEN_SHADE,   8, 11,  15, 13 },    /* eject button */
};

/* The spark: plane 0 and plane 1 words of each line */
static const UWORD spark[] =
{
    0x0200, 0x0000,
    0x0000, 0x0200,
    0x0500, 0x0200,
    0xC718, 0x3FE0,
    0x0500, 0x0200,
    0x0000, 0x0200,
    0x0200, 0x0000,
};
#define SPARK_HEIGHT    7
#define SPARK_HOTX      6
#define SPARK_HOTY      3

/* The lit drive light, in sprite colour 1 */
static const UWORD led[] =
{
    0xFF00, 0x0000,
    0xFF00, 0x0000,
};
#define LED_HEIGHT      2

/*
 * Chip RAM: a one line blank pointer, then the DMA streams of the spark,
 * the drive light and the disk
 */
#define POINTER_WORDS   (2 + 2 + 2)
#define SPARK_WORDS     (2 + 2 * SPARK_HEIGHT + 2)
#define LED_WORDS       (2 + 2 * LED_HEIGHT + 2)
#define SPARK_DATA      POINTER_WORDS
#define LED_DATA        (SPARK_DATA + SPARK_WORDS)
#define DISK_DATA       (LED_DATA + LED_WORDS)
#define CHIP_SIZE       ((DISK_DATA + BOOTDISK_SPRITES * BOOTDISK_WORDS) * sizeof(UWORD))

/* Sprite channels 2 to 7, by index into BootScreen.sprite[] */
#define SPARK           0
#define LED             1
#define DISK            2
#define SPRITE_COUNT    (DISK + BOOTDISK_SPRITES)
#define FIRST_SPRITE    2

#define COLOUR_REG(pen) ((APTR)(0xdff180 + ((pen) << 1)))

struct BootScreen
{
    struct BootDisk         disk;
    struct SimpleSprite     sprite[SPRITE_COUNT];
    struct BootSpritePos    led;
    struct Interrupt        vblank;
    UBYTE                   got;        /* the sprites reserved */
    BOOL                    animating;
    UWORD                   hstart;     /* the spark's position at the line start */
    UWORD                   frame;
    UWORD                  *chip;
};

#define GOT_DISK        (((1 << BOOTDISK_SPRITES) - 1) << DISK)

/*
 * Move the sprites on by a frame by changing their control words. The
 * display reads them after the vertical blank. The spark moves one pixel
 * along the line every frame.
 */
AROS_INTH1(BootVBlank, struct BootScreen *, bs)
{
    AROS_INTFUNC_INIT

    if ((bs->got & GOT_DISK) == GOT_DISK)
    {
        BOOL lit = bootdisk_Animate(&bs->disk);

        if (bs->got & (1 << LED))
            bootdisk_SetSprite(bs->sprite[LED].posctldata, &bs->led, 0,
                               lit ? LED_HEIGHT : 0);
    }

    if (bs->got & (1 << SPARK))
    {
        UWORD *data = bs->sprite[SPARK].posctldata;
        UWORD h = bs->hstart + (bs->frame++ & (LINE_WIDTH - 1));

        data[0] = (data[0] & 0xff00) | ((h >> 1) & 0xff);
        data[1] = (data[1] & ~1) | (h & 1);
    }

    return FALSE;

    AROS_INTFUNC_EXIT
}

/* Reserve a sprite for a stream in chip RAM and place it at (x, y). */
static BOOL PlaceSprite(struct BootScreen *bs, struct ViewPort *vp, UWORD k,
                        UWORD *data, UWORD height, WORD x, WORD y,
                        struct DOSBootBase *DOSBootBase)
{
    struct SimpleSprite *ss = &bs->sprite[k];

    ss->posctldata = data;
    ss->height = height;
    if (GetSprite(ss, FIRST_SPRITE + k) != FIRST_SPRITE + k)
        return FALSE;
    bs->got |= 1 << k;
    /* MoveSprite() finds the beam position. */
    MoveSprite(vp, ss, x, y);
    return TRUE;
}

static void DrawRects(struct RastPort *rp, const struct BootDiskRect *r,
                      UWORD n, WORD x, WORD y, const UBYTE *pens,
                      struct DOSBootBase *DOSBootBase)
{
    for (; n; n--, r++)
    {
        SetAPen(rp, pens ? pens[r->colour] : r->colour);
        RectFill(rp, x + r->x0, y + r->y0, x + r->x1, y + r->y1);
    }
}

static void DrawText(struct RastPort *rp, WORD cx, WORD y, UBYTE pen,
                     CONST_STRPTR text, UWORD len, struct DOSBootBase *DOSBootBase)
{
    SetAPen(rp, pen);
    Move(rp, cx - TextLength(rp, text, len) / 2, y + rp->TxBaseline);
    Text(rp, text, len);
}

static void DrawLogo(struct RastPort *rp, WORD x, WORD y, struct DOSBootBase *DOSBootBase)
{
    const ULONG size = BOOTLOGO_PLANES * BOOTLOGO_PLANESIZE + BOOTLOGO_WIDTH;
    UBYTE *planes = AllocMem(size, MEMF_CHIP | MEMF_CLEAR);
    struct BitMap bm;
    UWORD i;

    if (!planes)
        return;

    bootlogo_Unpack(planes, planes + BOOTLOGO_PLANES * BOOTLOGO_PLANESIZE);
    InitBitMap(&bm, BOOTLOGO_PLANES, BOOTLOGO_WIDTH, BOOTLOGO_HEIGHT);
    for (i = 0; i < BOOTLOGO_PLANES; i++)
        bm.Planes[i] = planes + i * BOOTLOGO_PLANESIZE;
    BltBitMapRastPort(&bm, 0, 0, rp, x, y, BOOTLOGO_WIDTH, BOOTLOGO_HEIGHT, 0xC0);

    FreeMem(planes, size);
}

/* Load the colours of each row of the logo with the Copper. */
static void ColourLogo(struct Screen *scr, WORD y, struct DOSBootBase *DOSBootBase)
{
    struct UCopList *ucl = AllocMem(sizeof(*ucl), MEMF_PUBLIC | MEMF_CLEAR);
    const UBYTE *table = NULL;
    UBYTE pen[BOOTLOGO_COLOURPENS];
    UWORD rgb[BOOTLOGO_COLOURPENS];
    UWORD row, i, n;

    if (!ucl)
        return;
    if (!UCopperListInit(ucl, BOOTLOGO_HEIGHT + BOOTLOGO_MOVES + 1 + BOOTLOGO_COLOURPENS + 1))
    {
        FreeMem(ucl, sizeof(*ucl));
        return;
    }

    for (row = 0; row < BOOTLOGO_HEIGHT; row++)
    {
        n = bootlogo_RowColours(&table, pen, rgb);
        if (n)
            CWAIT(ucl, y + row, 0);
        for (i = 0; i < n; i++)
        {
            CMove(ucl, COLOUR_REG(pen[i]), rgb[i]);
            CBump(ucl);
        }
    }

    /* Below the logo, the pens are back to drawing the picture. */
    CWAIT(ucl, y + BOOTLOGO_HEIGHT, 0);
    for (i = BOOTLOGO_FIRSTPEN; i < BOOTLOGO_FIRSTPEN + BOOTLOGO_COLOURPENS; i++)
    {
        CMove(ucl, COLOUR_REG(i), palette[i]);
        CBump(ucl);
    }
    CEND(ucl);

    /* The screen owns the list from here: CloseScreen() frees it. */
    Forbid();
    scr->ViewPort.UCopIns = ucl;
    Permit();
    MakeScreen(scr);
    RethinkDisplay();
}

struct Screen *NoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    /*
     * Quiet: dosboot_Init() calls this on every pass of its retry loop,
     * and a machine with no display driver must still keep retrying -
     * the medium it is waiting for may not have enumerated yet.
     */
    struct Screen *scr = OpenBootScreenType(DOSBootBase, SCREEN_WIDTH,
                                            SCREEN_DEPTH, FALSE, TRUE);
    struct BootScreen *bs;
    struct RastPort *rp;
    struct ViewPort *vp;
    WORD left, top;
    UWORD i;

    if (!scr)
        return NULL;

    rp = &scr->RastPort;
    vp = &scr->ViewPort;
    LoadRGB4(vp, (UWORD *)palette, sizeof(palette) / sizeof(palette[0]));

    bs = AllocMem(sizeof(*bs), MEMF_PUBLIC | MEMF_CLEAR);
    if (bs)
    {
        bs->chip = AllocMem(CHIP_SIZE, MEMF_CHIP | MEMF_CLEAR);
        DOSBootBase->animData = bs;
    }

    /* A window lets us hide the mouse pointer. */
    {
        struct NewWindow nw =
        {
            0, 0,
            scr->Width, scr->Height,
            0, 0,
            0,
            WFLG_ACTIVATE | WFLG_BORDERLESS | WFLG_BACKDROP,
            NULL,
            NULL,
            NULL,
            scr,
            NULL,
            0, 0,
            scr->Width, scr->Height,
            CUSTOMSCREEN
        };

        DOSBootBase->bm_Window = OpenWindow(&nw);
        if (DOSBootBase->bm_Window && bs && bs->chip)
            SetPointer(DOSBootBase->bm_Window, bs->chip, 1, 16, 0, 0);
    }

    left = (scr->Width - SCREEN_WIDTH) / 2;
    top = (scr->Height - LAYOUT_HEIGHT) / 2;
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;

    DrawLogo(rp, left + LOGO_X, top + LOGO_Y, DOSBootBase);
    ColourLogo(scr, top + LOGO_Y, DOSBootBase);

    /* The copper line glows brightest in its middle. */
    for (i = 0; i < 8; i++)
    {
        WORD x = left + LINE_X + i * 16;
        WORD mirror = left + LINE_X + LINE_WIDTH - 16 - i * 16;

        SetAPen(rp, PEN_LINE + i);
        RectFill(rp, x, top + LINE_Y, x + 15, top + LINE_Y + 1);
        RectFill(rp, mirror, top + LINE_Y, mirror + 15, top + LINE_Y + 1);
    }

    DrawRects(rp, drive, sizeof(drive) / sizeof(drive[0]),
              left + DRIVE_X, top + DRIVE_Y, NULL, DOSBootBase);

    SetDrMd(rp, JAM1);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + TITLE_Y, PEN_BLACK,
             TITLE, sizeof(TITLE) - 1, DOSBootBase);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + CREDIT_Y, PEN_SHADE,
             CREDIT, sizeof(CREDIT) - 1, DOSBootBase);

    if (bs && bs->chip)
    {
        UWORD *data = bs->chip + SPARK_DATA;

        CopyMem(spark, data + 2, sizeof(spark));
        if (PlaceSprite(bs, vp, SPARK, data, SPARK_HEIGHT,
                        left + LINE_X - SPARK_HOTX, top + LINE_Y - SPARK_HOTY,
                        DOSBootBase))
            bs->hstart = ((data[0] & 0xff) << 1) | (data[1] & 1);

        /* The light stays off until the disk is in. */
        data = bs->chip + LED_DATA;
        CopyMem(led, data + 2, sizeof(led));
        if (PlaceSprite(bs, vp, LED, data, LED_HEIGHT,
                        left + LED_X, top + LED_Y, DOSBootBase))
        {
            bootdisk_ReadSprite(&bs->led, data);
            bootdisk_SetSprite(data, &bs->led, 0, 0);
        }

        data = bs->chip + DISK_DATA;
        bootdisk_Init(&bs->disk, data);
        for (i = 0; i < BOOTDISK_SPRITES; i++, data += BOOTDISK_WORDS)
        {
            if (!PlaceSprite(bs, vp, DISK + i, data, BOOTDISK_FLOPPY_HEIGHT,
                             left + DISK_X + 16 * i, top + DISK_Y, DOSBootBase))
                break;
            bootdisk_ReadSprite(&bs->disk.pos[i], data);
        }

        if (bs->got)
        {
            /*
             * Ahead of the other vertical blank servers: the display reads
             * the control words as the vertical blank ends.
             */
            bs->vblank.is_Node.ln_Type = NT_INTERRUPT;
            bs->vblank.is_Node.ln_Pri = 30;
            bs->vblank.is_Node.ln_Name = "Boot screen animation";
            bs->vblank.is_Code = (VOID_FUNC)BootVBlank;
            bs->vblank.is_Data = bs;
            AddIntServer(INTB_VERTB, &bs->vblank);
            bs->animating = TRUE;
        }
    }

    /*
     * Without all of its sprites, the floppy disk waits below the drive.
     * Those it has show the same picture.
     */
    if (!bs || (bs->got & GOT_DISK) != GOT_DISK)
        DrawRects(rp, bootdisk_floppy, BOOTDISK_FLOPPY_RECTS, left + DISK_X,
                  top + DISK_Y, diskpen, DOSBootBase);

    return scr;
}

void anim_Animate(struct Screen *scr, struct DOSBootBase *DOSBootBase)
{
    /* The sprites move themselves. */
}

void CloseNoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    struct BootScreen *bs = DOSBootBase->animData;

    if (DOSBootBase->bm_Screen)
    {
        if (bs)
        {
            UWORD k;

            if (bs->animating)
                RemIntServer(INTB_VERTB, &bs->vblank);
            for (k = 0; k < SPRITE_COUNT; k++)
                if (bs->got & (1 << k))
                    FreeSprite(FIRST_SPRITE + k);
            /* The display reads the sprites' data until the frame after
               the next vertical blank has started. */
            if (bs->got)
            {
                WaitTOF();
                WaitTOF();
            }
            bs->animating = FALSE;
            bs->got = 0;
        }
        CloseBootScreen(DOSBootBase->bm_Screen, DOSBootBase);
        DOSBootBase->bm_Screen = NULL;
    }

    if (bs)
    {
        if (bs->chip)
            FreeMem(bs->chip, CHIP_SIZE);
        FreeMem(bs, sizeof(*bs));
        DOSBootBase->animData = NULL;
    }
}
