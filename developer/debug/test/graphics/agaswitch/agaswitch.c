/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Displays made before AGA is enabled have to stay intact when they are shown
    again afterwards. The checks follow the live Copper program and compare the
    bytes that its bitplane DMA fetches for each line with the bitmap's rows.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/view.h>
#include <hardware/custom.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

#define BACKGROUND      0x0080
#define NARROW_WIDTH    336     /* 42 bytes per row allow only 16 bit fetches */

struct dma
{
    ULONG plane;
    UWORD start, stop, fmode;
    WORD odd, even;
};

static ULONG standard;
static WORD rows;
static ULONG failures;

static void frames(WORD count)
{
    while (count-- > 0)
        WaitTOF();
}

static void check(const char *name, BOOL ok)
{
    bug("AGA SWITCH: %s %s\n", name, ok ? "PASS" : "FAIL");
    if (!ok)
        ++failures;
}

/* Run the displayed Copper program up to the end of this viewport's setup. A
 * register that a viewport does not set keeps its previous value. */
static BOOL find_dma(const struct ViewPort *vp, struct dma *dma)
{
    const UWORD *move = GfxBase->LOFlist, *start = move;
    ULONG next = 0;
    BOOL setup = FALSE;
    WORD i;

    memset(dma, 0, sizeof(*dma));
    if (GfxBase->copinit->fm0[0] == 0x01fc)
        dma->fmode = GfxBase->copinit->fm0[1];

    for (i = 0; move && i < 4000; ++i, move += 2)
    {
        if ((move[0] & 1) || move[0] == 0x008a)
        {
            /* A WAIT or a jump ends the setup of a viewport. */
            if (setup && vp->DspIns && start == vp->DspIns->CopLStart)
                return TRUE;
            if (move[0] == 0xffff)
                return FALSE;
            if (move[0] == 0x008a)
            {
                start = (const UWORD *)(IPTR)next;
                move = start - 2;
                setup = FALSE;
            }
            continue;
        }
        switch (move[0])
        {
            case 0x0084: next = (next & 0xffff) | ((ULONG)move[1] << 16); break;
            case 0x0086: next = (next & 0xffff0000) | move[1]; break;
            case 0x0092: dma->start = move[1]; break;
            case 0x0094: dma->stop = move[1]; break;
            case 0x00e0: dma->plane = (dma->plane & 0xffff) | ((ULONG)move[1] << 16); break;
            case 0x00e2:
                dma->plane = (dma->plane & 0xffff0000) | move[1];
                setup = TRUE;
                break;
            case 0x0108: dma->odd = move[1]; break;
            case 0x010a: dma->even = move[1]; break;
            case 0x01fc: dma->fmode = move[1]; break;
        }
    }
    return FALSE;
}

/* DMA always completes the fetch unit in which it reaches DDFSTOP. The first
 * check of a screen records its plane address, which must not change. */
static BOOL intact(const char *when, const struct ViewPort *vp, UWORD width, BOOL lace, ULONG *plane)
{
    BOOL hires = width > NARROW_WIDTH;
    LONG step = (LONG)vp->RasInfo->BitMap->BytesPerRow << (lace ? 1 : 0);
    struct dma dma;
    WORD unit, bytes;
    BOOL found = find_dma(vp, &dma), ok;

    switch (dma.fmode & 3)
    {
        case 0:  unit = 8; break;
        case 3:  unit = hires ? 16 : 32; break;
        default: unit = hires ? 8 : 16; break;
    }
    bytes = ((dma.stop - dma.start + unit - 1) / unit + 1) * unit / (hires ? 2 : 4);
    if (!*plane)
        *plane = dma.plane;
    ok = found && dma.plane == *plane && bytes * 8 >= width &&
         bytes + dma.odd == step && bytes + dma.even == step;
    bug("AGA SWITCH:   %s: %s, FMODE %lx, fetch %lx..%lx, %ld bytes, modulo %ld/%ld, row step %ld\n",
        when, found ? "displayed" : "not displayed", (ULONG)dma.fmode, (ULONG)dma.start,
        (ULONG)dma.stop, (LONG)bytes, (LONG)dma.odd, (LONG)dma.even, step);
    return ok;
}

static struct Screen *open_screen(ULONG key, WORD top, WORD width, WORD height, WORD depth, BOOL behind)
{
    struct Screen *screen = OpenScreenTags(NULL, SA_DisplayID, standard | key,
        SA_Top, top, SA_Width, width, SA_Height, height, SA_Depth, depth,
        SA_ShowTitle, FALSE, SA_Quiet, TRUE, SA_Behind, behind, TAG_DONE);

    frames(3);
    return screen;
}

/* Blanking the display makes the driver take over a lower chip revision. */
static BOOL disable_aga(void)
{
    struct Screen *screen = open_screen(LORES_KEY, 0, 320, rows, 2, FALSE);
    struct View *view = GfxBase->ActiView;

    if (!screen)
        return FALSE;
    SetChipRev(SETCHIPREV_ECS);
    LoadView(NULL);
    frames(2);
    LoadView(view);
    CloseScreen(screen);
    frames(2);
    return TRUE;
}

static BOOL aga_enabled(void)
{
    return (GfxBase->ChipRevBits0 & SETCHIPREV_AA) == SETCHIPREV_AA;
}

/* An old screen must be made without AGA for a test to mean anything. */
static struct Screen *open_old(ULONG key, WORD top, WORD width, WORD height)
{
    struct Screen *screen = disable_aga() ? open_screen(key, top, width, height, 2, FALSE) : NULL;
    struct dma dma;

    if (screen && (aga_enabled() || !find_dma(&screen->ViewPort, &dma) || (dma.fmode & 3)))
    {
        bug("AGA SWITCH:   the first screen was not made without AGA\n");
        CloseScreen(screen);
        screen = NULL;
    }
    return screen;
}

static const struct
{
    const char *name;
    ULONG key;
    WORD width;
}
old_modes[] =
{
    { "lores", LORES_KEY, 320 }, { "hires", HIRES_KEY, 640 }, { "interlaced", LORESLACE_KEY, 320 }
};

static const struct
{
    const char *name;
    ULONG key;
    WORD width, depth;
    BOOL revision;
}
new_modes[] =
{
    { "SetChipRev()", LORES_KEY, 320, 2, TRUE },
    { "a deep hires screen", HIRES_KEY, 640, 8, FALSE },
    { "a scan doubled screen", LORESSDBL_KEY, 320, 2, FALSE }
};

/* Cover the old screen with one that uses AGA, then uncover it again. */
static void test_covered(WORD o, WORD n)
{
    BOOL lace = old_modes[o].key == LORESLACE_KEY;
    struct Screen *old = open_old(old_modes[o].key, 0, old_modes[o].width, lace ? 2 * rows : rows);
    struct Screen *cover;
    ULONG plane = 0;
    BOOL ok = FALSE;

    if (old)
    {
        ok = intact("before AGA", &old->ViewPort, old_modes[o].width, lace, &plane);
        if (new_modes[n].revision)
            SetChipRev(SETCHIPREV_BEST);
        cover = open_screen(new_modes[n].key, 0, new_modes[n].width,
            new_modes[n].key == LORESSDBL_KEY ? rows / 2 : rows, new_modes[n].depth, FALSE);
        ok &= cover && aga_enabled();
        if (cover)
            CloseScreen(cover);
        frames(3);
        ok &= intact("with AGA", &old->ViewPort, old_modes[o].width, lace, &plane);
        CloseScreen(old);
    }
    bug("AGA SWITCH: %s screen, AGA enabled by %s\n", old_modes[o].name, new_modes[n].name);
    check("old screen shown again", ok);
}

/* Move the covering screen down instead. This screen is narrower than its rows,
 * so the wider AGA fetch needs another modulo. */
static void test_uncovered(ULONG key)
{
    BOOL lace = key == LORESLACE_KEY;
    WORD height = lace ? 2 * rows : rows;
    struct Screen *old = open_old(key, 0, 304, height), *cover;
    ULONG plane = 0;
    BOOL ok = FALSE;

    if (old)
    {
        ok = intact("before AGA", &old->ViewPort, 304, lace, &plane);
        SetChipRev(SETCHIPREV_BEST);
        cover = open_screen(key, 0, 320, height, 2, FALSE);
        ok &= cover != NULL;
        if (cover)
            MoveScreen(cover, 0, lace ? 180 : 90);
        frames(5);
        ok &= intact("uncovered", &old->ViewPort, 304, lace, &plane);
        if (cover)
            CloseScreen(cover);
        CloseScreen(old);
    }
    check(lace ? "old interlaced screen uncovered by MoveScreen()" :
                 "old screen uncovered by MoveScreen()", ok);
}

static void test_both_visible(void)
{
    struct Screen *old = open_old(LORES_KEY, 100, 320, 100), *back = NULL;
    ULONG plane = 0;
    BOOL ok = FALSE;

    if (old)
    {
        ok = intact("before AGA", &old->ViewPort, 320, FALSE, &plane);
        back = open_screen(LORESSDBL_KEY, 0, 320, rows / 2, 2, TRUE);
        ok &= back && aga_enabled() && intact("in front", &old->ViewPort, 320, FALSE, &plane);
        if (back)
            CloseScreen(back);
        CloseScreen(old);
    }
    check("old screen in front of a scan doubled one", ok);
}

/* The border above a screen has its background color. */
static void test_border(void)
{
    struct Screen *old = open_old(LORES_KEY, 0, 320, rows);
    const UWORD *move = GfxBase->copinit->diagstrt;
    LONG border = -1;
    WORD i;

    if (old)
    {
        SetRGB4(&old->ViewPort, 0, 0, 8, 0);
        SetRGB4(&old->ViewPort, 1, 15, 15, 15);
        frames(3);
        SetChipRev(SETCHIPREV_BEST);
        SetRGB4(&old->ViewPort, 2, 15, 0, 15);
        frames(3);
        for (i = 0; border < 0 && i < 12; i += 2)
            if (move[i] == 0x0180)
                border = move[i + 1];
        CloseScreen(old);
    }
    bug("AGA SWITCH:   border color %lx\n", border);
    check("border of an old screen after a palette change", border == BACKGROUND);
}

static BOOL make_bitmap(struct BitMap *bitmap, WORD height)
{
    ULONG size;

    InitBitMap(bitmap, 2, NARROW_WIDTH, height);
    size = (ULONG)bitmap->BytesPerRow * height;
    bitmap->Planes[0] = AllocMem(2 * size, MEMF_CHIP | MEMF_CLEAR);
    bitmap->Planes[1] = bitmap->Planes[0] + size;
    return bitmap->Planes[0] != NULL;
}

static void free_bitmap(struct BitMap *bitmap)
{
    FreeMem(bitmap->Planes[0], 2 * (ULONG)bitmap->BytesPerRow * bitmap->Rows);
}

/* An application can show its View again without making it again. */
static void test_view(void)
{
    struct View view, *saved;
    struct ViewPort vp;
    struct RasInfo ri = {0};
    struct BitMap bitmap;
    struct Screen *cover;
    ULONG plane;
    BOOL ok = FALSE;

    if (!disable_aga() || !make_bitmap(&bitmap, 200))
    {
        check("old application View", FALSE);
        return;
    }
    plane = (IPTR)bitmap.Planes[0];
    saved = GfxBase->ActiView;
    InitView(&view);
    InitVPort(&vp);
    view.ViewPort = &vp;
    ri.BitMap = &bitmap;
    vp.RasInfo = &ri;
    vp.DWidth = 320;
    vp.DHeight = 200;
    vp.ColorMap = GetColorMap(32);
    if (vp.ColorMap)
    {
        MakeVPort(&view, &vp);
        MrgCop(&view);
        LoadView(&view);
        frames(3);
        ok = intact("before AGA", &vp, 320, FALSE, &plane);
        SetChipRev(SETCHIPREV_BEST);
        cover = open_screen(LORES_KEY, 0, 320, rows, 2, FALSE);
        ok &= cover != NULL;
        LoadView(&view);
        frames(3);
        ok &= intact("with AGA", &vp, 320, FALSE, &plane);
        LoadView(saved);
        frames(3);
        if (cover)
            CloseScreen(cover);
        FreeVPortCopLists(&vp);
        if (view.LOFCprList)
            FreeCprList(view.LOFCprList);
        if (view.SHFCprList && view.SHFCprList != view.LOFCprList)
            FreeCprList(view.SHFCprList);
        FreeColorMap(vp.ColorMap);
    }
    free_bitmap(&bitmap);
    check("old application View", ok);
}

/* Every visible screen has its own fetch width. */
static void test_mixed_widths(void)
{
    struct NewScreen ns = {0};
    struct BitMap bitmap;
    struct Screen *back, *front = NULL;
    ULONG plane, back_plane = 0;
    BOOL ok = FALSE;

    SetChipRev(SETCHIPREV_BEST);
    if (!make_bitmap(&bitmap, 100))
    {
        check("two fetch widths", FALSE);
        return;
    }
    plane = (IPTR)bitmap.Planes[0];
    back = open_screen(LORES_KEY, 0, 320, rows, 2, FALSE);
    ns.CustomBitMap = &bitmap;
    ns.Type = CUSTOMSCREEN | CUSTOMBITMAP | SCREENQUIET;
    ns.TopEdge = 100;
    ns.Width = NARROW_WIDTH;
    ns.Height = 100;
    ns.Depth = 2;
    if (back)
    {
        ok = intact("alone", &back->ViewPort, 320, FALSE, &back_plane);
        front = OpenScreenTags(&ns, SA_DisplayID, standard | LORES_KEY, TAG_DONE);
    }
    if (front)
    {
        frames(3);
        ok &= intact("behind", &back->ViewPort, 320, FALSE, &back_plane);
        ok &= intact("in front", &front->ViewPort, 320, FALSE, &plane);
        CloseScreen(front);
    }
    if (back)
        CloseScreen(back);
    free_bitmap(&bitmap);
    check("two fetch widths", ok && front);
}

int main(void)
{
    volatile struct Custom *custom = (struct Custom *)0xdff000;
    WORD o, n;

    if (!(custom->vposr & 0x0200))
    {
        bug("AGA SWITCH SKIP: requires AGA\n");
        return RETURN_OK;
    }
    standard = (GfxBase->DisplayFlags & NTSC) ? NTSC_MONITOR_ID : PAL_MONITOR_ID;
    rows = standard == PAL_MONITOR_ID ? 256 : 200;

    for (o = 0; o < 3; ++o)
        for (n = 0; n < 3; ++n)
            test_covered(o, n);
    test_uncovered(LORES_KEY);
    test_uncovered(LORESLACE_KEY);
    test_both_visible();
    test_border();
    test_view();
    test_mixed_widths();

    bug("AGA SWITCH TEST: %s, %ld failed\n", failures ? "FAIL" : "PASS", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
