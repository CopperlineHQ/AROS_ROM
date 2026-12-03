/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Native Amiga screen shown while no bootable medium is present
*/

/*
 * In the style of the Kickstart 2.x and 3.x insert-disk screen: a disk
 * labelled with the ROM version over a disk drive, on a grey background,
 * under the Copperline logo. It is a 320 pixel wide, 32 colour screen, so
 * it works on the original chipset.
 *
 * The logo is drawn with six pens; a user Copper list reloads four of them
 * on every row of the logo for the chrome gradient. A hardware sprite
 * sparks along the copper line under the logo, moved by a vertical blank
 * interrupt so the boot loop's timing is left alone.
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
#define LOGO_Y          12
#define LINE_X          32
#define LINE_WIDTH      256     /* a power of two: the spark wraps around */
#define LINE_Y          (LOGO_Y + BOOTLOGO_HEIGHT + 6)
#define DISK_X          128
#define DISK_Y          (LINE_Y + 14)
#define TITLE_Y         (DISK_Y + 74)
#define CREDIT_Y        (TITLE_Y + 12)

/* Pens 2 to 5 are also the logo's, with these colours below the logo */
enum
{
    PEN_BACK, PEN_BLACK, PEN_WHITE, PEN_LIGHT, PEN_DARK, PEN_SHADE,
    PEN_BLUE, PEN_LED, PEN_LINE
};

static const UWORD palette[] =
{
    0xAAA, 0x000, 0xFFF, 0xDDD, 0x444, 0x666, 0x68B, 0xE83,
    /* The copper line, from its ends to its middle */
    0x998, 0xA87, 0xB76, 0xC75, 0xD74, 0xE73, 0xF84, 0xFA6,
    /* Sprites 0 and 1, the hidden pointer */
    0x000, 0x000, 0x000, 0x000,
    /* Sprites 2 and 3, the spark */
    0x000, 0xE73, 0xFB8, 0xFFF
};

/* Rectangles relative to the top left corner of the disk */
static const struct
{
    BYTE pen, x0, y0, x1, y1;
} picture[] =
{
    /* The disk */
    { PEN_BLACK,   0,  0, 63, 47 },
    { PEN_DARK,    1,  1, 62, 47 },
    { PEN_WHITE,   8,  1, 55, 33 },     /* label */
    { PEN_LIGHT,   8, 34, 55, 34 },
    { PEN_BLUE,   12, 26, 51, 26 },
    { PEN_BLUE,   12, 30, 51, 30 },
    { PEN_LIGHT,  18, 38, 45, 47 },     /* shutter */
    { PEN_SHADE,  18, 38, 45, 38 },
    { PEN_DARK,   34, 40, 39, 47 },
    /* The drive */
    { PEN_BLACK, -28, 48, 91, 65 },
    { PEN_LIGHT, -27, 49, 90, 64 },
    { PEN_SHADE, -27, 63, 90, 64 },
    { PEN_BLACK,  -4, 52, 67, 55 },     /* slot */
    { PEN_DARK,   -4, 55, 67, 55 },
    { PEN_LED,    74, 58, 81, 59 },
    { PEN_SHADE, -20, 58, -13, 60 },    /* eject button */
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

/* Chip RAM: a one line blank pointer, then the spark's DMA stream */
#define POINTER_WORDS   (2 + 2 + 2)
#define SPARK_WORDS     (2 + 2 * SPARK_HEIGHT + 2)
#define CHIP_SIZE       ((POINTER_WORDS + SPARK_WORDS) * sizeof(UWORD))

#define COLOUR_REG(pen) ((APTR)(0xdff180 + ((pen) << 1)))

struct BootScreen
{
    struct SimpleSprite spark;
    struct Interrupt    vblank;
    BOOL                sparking;
    UWORD               hstart;     /* the spark's position at the line start */
    UWORD               frame;
    UWORD              *chip;
};

/*
 * Move the spark one pixel along the line every frame by changing the
 * horizontal start in its control words. The display reads them after
 * the vertical blank.
 */
AROS_INTH1(SparkVBlank, struct BootScreen *, bs)
{
    AROS_INTFUNC_INIT

    UWORD *data = bs->spark.posctldata;
    UWORD h = bs->hstart + (bs->frame++ & (LINE_WIDTH - 1));

    data[0] = (data[0] & 0xff00) | ((h >> 1) & 0xff);
    data[1] = (data[1] & ~1) | (h & 1);

    return FALSE;

    AROS_INTFUNC_EXIT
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
    WORD left, top;
    UWORD i;

    if (!scr)
        return NULL;

    rp = &scr->RastPort;
    LoadRGB4(&scr->ViewPort, (UWORD *)palette, sizeof(palette) / sizeof(palette[0]));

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

    for (i = 0; i < sizeof(picture) / sizeof(picture[0]); i++)
    {
        WORD x = left + DISK_X, y = top + DISK_Y;

        SetAPen(rp, picture[i].pen);
        RectFill(rp, x + picture[i].x0, y + picture[i].y0,
                 x + picture[i].x1, y + picture[i].y1);
    }

    SetDrMd(rp, JAM1);
    DrawText(rp, left + DISK_X + 32, top + DISK_Y + 8, PEN_BLACK,
             VERSION, sizeof(VERSION) - 1, DOSBootBase);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + TITLE_Y, PEN_BLACK,
             TITLE, sizeof(TITLE) - 1, DOSBootBase);
    DrawText(rp, left + SCREEN_WIDTH / 2, top + CREDIT_Y, PEN_SHADE,
             CREDIT, sizeof(CREDIT) - 1, DOSBootBase);

    if (bs && bs->chip)
    {
        UWORD *data = bs->chip + POINTER_WORDS;

        CopyMem(spark, data + 2, sizeof(spark));
        bs->spark.posctldata = data;
        bs->spark.height = SPARK_HEIGHT;
        if (GetSprite(&bs->spark, 2) == 2)
        {
            /* MoveSprite() finds the beam position of the line start. */
            MoveSprite(&scr->ViewPort, &bs->spark, left + LINE_X - SPARK_HOTX,
                       top + LINE_Y - SPARK_HOTY);
            bs->hstart = ((data[0] & 0xff) << 1) | (data[1] & 1);
            bs->vblank.is_Node.ln_Type = NT_INTERRUPT;
            bs->vblank.is_Node.ln_Name = "Boot screen spark";
            bs->vblank.is_Code = (VOID_FUNC)SparkVBlank;
            bs->vblank.is_Data = bs;
            AddIntServer(INTB_VERTB, &bs->vblank);
            bs->sparking = TRUE;
        }
    }

    return scr;
}

void anim_Animate(struct Screen *scr, struct DOSBootBase *DOSBootBase)
{
    /* The spark moves itself. */
}

void CloseNoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    struct BootScreen *bs = DOSBootBase->animData;

    if (DOSBootBase->bm_Screen)
    {
        if (bs && bs->sparking)
        {
            RemIntServer(INTB_VERTB, &bs->vblank);
            FreeSprite(bs->spark.num);
            /* The display reads the spark's data until the frame after
               the next vertical blank has started. */
            WaitTOF();
            WaitTOF();
            bs->sparking = FALSE;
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
