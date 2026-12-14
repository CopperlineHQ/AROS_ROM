/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Native Amiga screen shown while no bootable medium is present
*/

/*
 * A hires chrome logo above a twilight skyline. The playfield uses three
 * bitplanes on OCS. A user Copper list colours the logo, the sky
 * and the grid, and sets the hardware sprite colours. The stars, spark,
 * drive light and alternating disks move at vertical blank, independently
 * of the boot loop.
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
#include "bootscene.h"

#define STR(x)          #x
#define XSTR(x)         STR(x)
#define VERSION         XSTR(ROM_VERSION) "." XSTR(ROM_REVISION)
#ifdef ADATE
#define TITLE           "Copperline ROM " VERSION " (" ADATE ")"
#else
#define TITLE           "Copperline ROM " VERSION
#endif
#define CREDIT          "Based on AROS"

/* The pens of the disk's sprite colours, to draw it without sprites */
static const UBYTE diskpen[] = { PEN_SKY, PEN_BACK, PEN_DARK, PEN_WHITE };

/* The drive, relative to its top left corner */
static const struct BootDiskRect drive[] =
{
    { PEN_BACK,    0,  0, 119, 17 },
    { PEN_WHITE,   1,  1, 118, 16 },
    { PEN_LIGHT,   2,  2, 118, 16 },
    { PEN_TRIM,    2, 11, 118, 14 },
    { PEN_DARK,    2, 14, 118, 16 },
    { PEN_SHADE,   2, 16, 118, 16 },
    { PEN_WHITE,  22,  6,  97, 11 },
    { PEN_DARK,   22,  5,  97, 10 },
    { PEN_BACK,   23,  6,  96, 10 },    /* slot */
    { PEN_SHADE, 100, 11, 111, 14 },    /* light */
    { PEN_BACK,    7, 10,  17, 14 },    /* eject button */
    { PEN_WHITE,   8, 11,  16, 13 },
    { PEN_DARK,    8, 12,  16, 13 },
};

/* Drive light first, then the spark. The stars follow the spark in the
 * same stream. MEMF_CLEAR supplies the trailing pair of zero words. */
static const UWORD lights[] =
{
    0, 0,
    0xFF00, 0x0000,
    0xFF00, 0x0000,
    0, 0,
    0, 0,
    0x0200, 0x0000,
    0x0000, 0x0200,
    0x0500, 0x0200,
    0xC718, 0x3FE0,
    0x0500, 0x0200,
    0x0000, 0x0200,
    0x0200, 0x0000,
};
#define LED_HEIGHT      2

/*
 * Chip RAM: a blank pointer, drive light, spark with stars, and disk.
 */
#define POINTER_WORDS   (2 + 2 + 2)
#define LED_DATA        POINTER_WORDS
#define SPARK_DATA      (LED_DATA + 2 + 2 * LED_HEIGHT + 2)
#define DISK_DATA       (SPARK_DATA + SPARK_WORDS + STAR_WORDS + 2)
#define CHIP_WORDS      (DISK_DATA + BOOTDISK_SPRITES * BOOTDISK_WORDS)

/* Sprite channels 2 to 7, by index into BootScreen.sprite[] */
#define SPARK           0
#define LED             1
#define DISK            2
#define SPRITE_COUNT    (DISK + BOOTDISK_SPRITES)
#define FIRST_SPRITE    2

#define COUNT(a)        (sizeof(a) / sizeof((a)[0]))
#define COLOUR_REG(pen) ((APTR)(0xdff180 + ((pen) << 1)))

struct BootScreen
{
    struct BootDisk         disk;
    struct BootStars        stars;
    struct SimpleSprite     sprite[SPRITE_COUNT];
    struct BootSpritePos    led;
    struct Interrupt        vblank;
    APTR                    low;        /* the held low Chip RAM */
    ULONG                   lowsize;
    UBYTE                   got;        /* the sprites reserved */
    UWORD                   chip[CHIP_WORDS];
};

#define GOT_DISK        (((1 << BOOTDISK_SPRITES) - 1) << DISK)

/*
 * Boot blocks may load to any Chip RAM that Kickstart leaves free, from
 * about 0x12000 up, without allocating it. Intuition keeps some of what
 * it makes for its first screen after the screen closes. So hold the low
 * Chip RAM while this screen is open: the screen and what Intuition keeps
 * then sit above it, and it is free again when a boot block is read.
 */
#define LOW_HOLD        (192 * 1024)
#define SCREEN_ROOM     (128 * 1024)
#define LOW_HOLD_MIN    (16 * 1024)

static void HoldLowChip(struct BootScreen *bs)
{
    IPTR room = AvailMem(MEMF_CHIP | MEMF_LARGEST);
    ULONG size = LOW_HOLD;

    /* Ask only for free memory: a failed AllocMem() expunges libraries. */
    if (room < SCREEN_ROOM + LOW_HOLD_MIN)
        return;
    if (size > room - SCREEN_ROOM)
        size = room - SCREEN_ROOM;
    bs->low = AllocMem(size, MEMF_CHIP);
    if (bs->low)
        bs->lowsize = size;
}

static void ReleaseLowChip(struct BootScreen *bs)
{
    if (bs->low)
    {
        FreeMem(bs->low, bs->lowsize);
        bs->low = NULL;
    }
}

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
        bootstars_Animate(&bs->stars, bs->chip + SPARK_DATA);

    return FALSE;

    AROS_INTFUNC_EXIT
}

/* Channels 2 and 3 are the lights. Channels 4..7 carry the disk. */
static const struct
{
    UBYTE x, y, height;
    UWORD offset;
} positions[SPRITE_COUNT] =
{
    { LINE_X - SPARK_HOTX, LINE_Y - SPARK_HOTY, SPARK_HEIGHT, SPARK_DATA },
    { LED_X, LED_Y, LED_HEIGHT, LED_DATA },
    { DISK_X,      DISK_Y, BOOTDISK_FLOPPY_HEIGHT, DISK_DATA },
    { DISK_X + 16, DISK_Y, BOOTDISK_FLOPPY_HEIGHT, DISK_DATA + BOOTDISK_WORDS },
    { DISK_X + 32, DISK_Y, BOOTDISK_FLOPPY_HEIGHT, DISK_DATA + 2 * BOOTDISK_WORDS },
    { DISK_X + 48, DISK_Y, BOOTDISK_FLOPPY_HEIGHT, DISK_DATA + 3 * BOOTDISK_WORDS }
};

static void DrawRects(struct RastPort *rp, const struct BootDiskRect *r,
                      UWORD n, LONG x, LONG y, const UBYTE *pens,
                      struct DOSBootBase *DOSBootBase)
{
    for (; n; n--, r++)
    {
        SetAPen(rp, pens ? pens[r->colour] : r->colour);
        RectFill(rp, x + X_SCALE * r->x0, y + r->y0,
                 x + X_SCALE * (r->x1 + 1) - 1, y + r->y1);
    }
}

static void DrawText(struct RastPort *rp, LONG cx, LONG y, ULONG pen,
                     CONST_STRPTR text, ULONG len, struct DOSBootBase *DOSBootBase)
{
    SetAPen(rp, pen);
    Move(rp, cx - (UWORD)TextLength(rp, text, len) / 2, y + rp->TxBaseline);
    Text(rp, text, len);
}

static void DrawScene(struct RastPort *rp, WORD x, WORD y, struct DOSBootBase *DOSBootBase)
{
    const ULONG size = SCREEN_DEPTH * SCENE_PLANESIZE + BOOTLOGO_SCRATCH;
    /* Allocate temporary artwork from the high end on Chip-only machines. */
    UBYTE *planes = AllocMem(size, MEMF_CHIP | MEMF_CLEAR | MEMF_REVERSE);
    struct BitMap bm;
    UWORD i;

    if (!planes)
        return;

    bootlogo_Unpack(planes, planes + SCREEN_DEPTH * SCENE_PLANESIZE);
    InitBitMap(&bm, SCREEN_DEPTH, SCREEN_WIDTH, SCENE_HEIGHT);
    for (i = 0; i < SCREEN_DEPTH; i++)
        bm.Planes[i] = planes + i * SCENE_PLANESIZE;
    BltBitMapRastPort(&bm, 0, 0, rp, x, y, SCREEN_WIDTH, SCENE_HEIGHT, 0xC0);

    WaitBlit();
    FreeMem(planes, size);
}

static BOOL ColourScreen(struct Screen *scr, WORD y, struct DOSBootBase *DOSBootBase)
{
    struct UCopList *ucl = AllocMem(sizeof(*ucl), MEMF_PUBLIC | MEMF_CLEAR | MEMF_REVERSE);
    UWORD i;

    if (!ucl)
        return FALSE;
    /* List end and one spare slot so CBump need not grow it. */
    if (!UCopperListInit(ucl, COUNT(colours) + 2))
    {
        FreeCopList(ucl->FirstCopList);
        FreeMem(ucl, sizeof(*ucl));
        return FALSE;
    }

    for (i = 0; i < COUNT(colours); i++)
    {
        UWORD word = colours[i];

        if (word >= 0xf000)
            CWait(ucl, y + (word & 0xff), 0);
        else
            CMove(ucl, COLOUR_REG(registers[word >> 12]), word & 0xfff);
        CBump(ucl);
    }
    CEND(ucl);

    /* The screen owns the list from here: CloseScreen() frees it. */
    Forbid();
    scr->ViewPort.UCopIns = ucl;
    Permit();
    MakeScreen(scr);
    RethinkDisplay();
    return TRUE;
}

struct Screen *NoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    /*
     * Quiet: dosboot_Init() calls this on every pass of its retry loop,
     * and a machine with no display driver must still keep retrying -
     * the medium it is waiting for may not have enumerated yet.
     */
    struct Screen *scr;
    struct BootScreen *bs;
    struct RastPort *rp;
    struct ViewPort *vp;
    WORD left, top;
    UWORD i;
    BOOL coloured;

    /* One allocation holds the animation state and all live DMA streams. */
    bs = AllocMem(sizeof(*bs), MEMF_CHIP | MEMF_CLEAR | MEMF_REVERSE);
    if (bs)
        HoldLowChip(bs);

    scr = OpenBootScreenType(DOSBootBase, SCREEN_WIDTH, SCREEN_DEPTH, FALSE, TRUE);
    if (!scr)
    {
        if (bs)
        {
            ReleaseLowChip(bs);
            FreeMem(bs, sizeof(*bs));
        }
        return NULL;
    }

    rp = &scr->RastPort;
    vp = &scr->ViewPort;
    LoadRGB4(vp, (UWORD *)palette, COUNT(palette));
    DOSBootBase->animData = bs;

    /* A window lets us hide the mouse pointer. */
    {
        struct NewWindow nw =
        {
            .Flags = WFLG_ACTIVATE | WFLG_BORDERLESS | WFLG_BACKDROP,
            .Type = CUSTOMSCREEN
        };

        nw.Width = scr->Width;
        nw.Height = scr->Height;
        nw.Screen = scr;
        DOSBootBase->bm_Window = OpenWindow(&nw);
        if (DOSBootBase->bm_Window && bs)
            SetPointer(DOSBootBase->bm_Window, bs->chip, 1, 16, 0, 0);
    }

    left = (scr->Width - SCREEN_WIDTH) / 2;
    top = (scr->Height - LAYOUT_HEIGHT) / 2;
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;

    coloured = ColourScreen(scr, top + LOGO_Y, DOSBootBase);
    DrawScene(rp, left, top + LOGO_Y, DOSBootBase);

    DrawRects(rp, drive, COUNT(drive),
              left + X_SCALE * DRIVE_X, top + DRIVE_Y, NULL, DOSBootBase);

    SetDrMd(rp, JAM1);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + TITLE_Y, PEN_WHITE,
             TITLE, sizeof(TITLE) - 1, DOSBootBase);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + CREDIT_Y, PEN_COPPER,
             CREDIT, sizeof(CREDIT) - 1, DOSBootBase);

    if (coloured && bs)
    {
        CopyMem(lights, bs->chip + LED_DATA, sizeof(lights));
        bootdisk_Init(&bs->disk, bs->chip + DISK_DATA);

        for (i = 0; i < SPRITE_COUNT; i++)
        {
            struct SimpleSprite *ss = &bs->sprite[i];
            UWORD *data = bs->chip + positions[i].offset;

            ss->posctldata = data;
            ss->height = positions[i].height;
            if (GetSprite(ss, FIRST_SPRITE + i) != FIRST_SPRITE + i)
                continue;
            bs->got |= 1 << i;
            /* MoveSprite finds the beam position for this screen. */
            MoveSprite(vp, ss, left + X_SCALE * positions[i].x, top + positions[i].y);
            if (i == SPARK)
                bootstars_Init(&bs->stars, data);
            else
            {
                /* VBlank starts the disk only if all four channels are
                 * available, and lights the LED once the disk is in. */
                bootdisk_ReadSprite(i == LED ? &bs->led : &bs->disk.pos[i - DISK], data);
                data[0] = data[1] = 0;
            }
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
        }
    }

    /* Without all four sprites, draw a stationary floppy in the playfield. */
    if (!bs || (bs->got & GOT_DISK) != GOT_DISK)
        DrawRects(rp, bootdisk_floppy, BOOTDISK_FLOPPY_RECTS, left + X_SCALE * DISK_X,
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
        if (bs && bs->got)
        {
            UWORD k;

            RemIntServer(INTB_VERTB, &bs->vblank);
            for (k = 0; k < SPRITE_COUNT; k++)
                if (bs->got & (1 << k))
                    FreeSprite(FIRST_SPRITE + k);
            /* The display reads the sprites' data until the frame after
               the next vertical blank has started. */
            WaitTOF();
            WaitTOF();
        }
        CloseBootScreen(DOSBootBase->bm_Screen, DOSBootBase);
        DOSBootBase->bm_Screen = NULL;
    }

    if (bs)
    {
        ReleaseLowChip(bs);
        FreeMem(bs, sizeof(*bs));
        DOSBootBase->animData = NULL;
    }
}
