/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

/*
 * The screen shown while no bootable medium is present. This animation
 * code draws a picture centered on the screen and flashes a specified
 * region once per second. Architectures can replace this file to show a
 * screen of their own.
 */

#include <aros/debug.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include "bootanim.h"

extern struct AnimData *banm_Init(struct Screen *scr, struct DOSBootBase *DOSBootBase);
extern void banm_Dispose(struct DOSBootBase *DOSBootBase);
extern void banm_ShowFrame(struct Screen *scr, BOOL init, struct DOSBootBase *DOSBootBase);

// core flags...
#define STATEF_POINTERHIDE              (1 << 0)

void WriteChunkRegion(struct DOSBootBase *DOSBootBase,
                                    struct RastPort *rp, UWORD x, UWORD y, UWORD width,
                                    UBYTE *data, UWORD regx, UWORD regy, UWORD regwidth, UWORD regheight)
{
    /* Native planar: blit the region straight from the planar source bitmap.
     * The blitter does planar->planar in hardware - no per-pixel CPU C2P.
     * srcbm is only set up when the image was emitted planar (m68k); otherwise
     * it is NULL and we fall through to the chunky path. */
    struct AnimData *ad = DOSBootBase->animData;

    if (ad && ad->srcbm)
    {
        BltBitMap(ad->srcbm, regx, regy,
                  rp->BitMap, x + regx, y + regy,
                  regwidth, regheight, 0xC0 /* copy */, 0xFF, NULL);
        return;
    }

    WriteChunkyPixels(rp, x + regx, y + regy,
                                    x + regx + regwidth - 1, y + regy + regheight - 1,
                                    data + regx + (regy * width), width);
}

static APTR anim_Init(struct Screen *scr, struct DOSBootBase *DOSBootBase)
{
    struct AnimData *ad;

    D(bug("Screen: %dx%dx%d\n", scr->Width, scr->Height, scr->RastPort.BitMap->Depth));

    ad = banm_Init(scr, DOSBootBase);
    if (ad)
    {
        D(bug("[dosboot] %s: ad @ 0x%p\n", __func__, ad);)
        /* The mouse pointer is blanked earlier (right after OpenWindow in
           NoBootMediaScreen) so it doesn't linger during animation setup. */
        ad->ad_State |= STATEF_POINTERHIDE;
        SetAPen(&scr->RastPort, 0);
        RectFill(&scr->RastPort, 0, 0, scr->Width, scr->Height);
        DOSBootBase->animData = ad;
        DOSBootBase->delayTicks = 25;   /* We run at 2 frames per second */

        banm_ShowFrame(scr, TRUE, DOSBootBase);
        return ad;
    }

    return NULL;
}

void anim_Animate(struct Screen *scr, struct DOSBootBase *DOSBootBase)
{
    struct AnimData *ad = DOSBootBase->animData;
    if (ad)
    {
        ad->frame = ad->tick++ % ad->framecnt;
        D(bug("[dosboot] %s: frame %u, tick %u\n", __func__, ad->frame, ad->tick);)
        banm_ShowFrame(scr, FALSE, DOSBootBase);
    }
}

static void anim_Stop(struct DOSBootBase *DOSBootBase)
{
    struct AnimData *ad = DOSBootBase->animData;
    if (ad)
    {
        if (ad->ad_State & STATEF_POINTERHIDE)
        {
            FreeMem(DOSBootBase->blank_pointer, BOOT_POINTER_SIZE);
            DOSBootBase->blank_pointer = NULL;
        }
        banm_Dispose(DOSBootBase);
    }
}

struct Screen *NoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    /*
     * Quiet: dosboot_Init() calls this on every pass of its retry loop,
     * and a machine with no display driver must still keep retrying -
     * the medium it is waiting for may not have enumerated yet.
     */
    struct Screen *scr = OpenBootScreenType(DOSBootBase, 640, 4, TRUE, TRUE);

    if (scr)
    {
        /* Having a window allows us to control the shape of the mouse cursor
           through Intuition functions. */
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

        /* Hide the mouse pointer immediately, before the (slower) animation
           setup runs, so the default arrow doesn't linger over the screen. */
        if (DOSBootBase->bm_Window)
        {
            DOSBootBase->blank_pointer = AllocMem(BOOT_POINTER_SIZE,
                                                   MEMF_CHIP | MEMF_CLEAR);
            if (DOSBootBase->blank_pointer)
                SetPointer(DOSBootBase->bm_Window, DOSBootBase->blank_pointer,
                           BOOT_POINTER_HEIGHT, 16, 0, 0);
        }

        if (!anim_Init(scr, DOSBootBase))
        {
            SetAPen(&scr->RastPort, 1);
            Move(&scr->RastPort, 215, 120);
            Text(&scr->RastPort, "No bootable media found...", 26);
        }
    }

    return scr;
}

void CloseNoBootMediaScreen(struct DOSBootBase *DOSBootBase)
{
    if (DOSBootBase->bm_Screen)
    {
        CloseBootScreen(DOSBootBase->bm_Screen, DOSBootBase);
        DOSBootBase->bm_Screen = NULL;
    }

    anim_Stop(DOSBootBase);
}
