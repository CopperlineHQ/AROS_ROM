/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run on a four-colour Workbench. A classic icon can have a gadget one
 * row taller than its normal and selected planar images. */
#include <aros/debug.h>
#include <exec/memory.h>
#include <intuition/screens.h>
#include <intuition/imageclass.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#include <proto/intuition.h>
#include <workbench/icon.h>
#include <string.h>

static BOOL test_images(struct Screen *screen, struct BitMap *bitmap)
{
    enum { width = 256, height = 96, plane = width / 8 * height };
    struct DiskObject *icon = NewDiskObject(WBTOOL);
    struct Image normal = {0}, selected = {0};
    struct RastPort rp;
    struct TagItem tags[] = {
        { ICONDRAWA_Borderless, TRUE }, { ICONDRAWA_EraseBackground, FALSE },
        { TAG_DONE }
    };
    UBYTE *pixels = AllocMem(4 * plane, MEMF_CHIP | MEMF_CLEAR);
    BOOL ok = FALSE;

    if (!pixels || !icon)
        goto done;
    memset(pixels, 0xff, plane);
    memset(pixels + 3 * plane, 0xff, plane);
    normal.Width = width;
    normal.Height = height;
    normal.Depth = 2;
    normal.PlanePick = 3;
    normal.ImageData = (UWORD *)pixels;
    selected = normal;
    selected.ImageData = (UWORD *)(pixels + 2 * plane);
    icon->do_Gadget.Flags = GFLG_GADGIMAGE | GFLG_GADGHIMAGE;
    icon->do_Gadget.Width = width;
    icon->do_Gadget.Height = height + 1;
    icon->do_Gadget.GadgetRender = &normal;
    icon->do_Gadget.SelectRender = &selected;

    InitRastPort(&rp);
    rp.BitMap = bitmap;
    for (unsigned pass = 0; pass < 2; ++pass) {
        ULONG before = AvailMem(MEMF_CHIP);
        if (!LayoutIconA(icon, screen, NULL))
            goto done;
        LONG cost = before - AvailMem(MEMF_CHIP);
        SetRast(&rp, 3);
        DrawIconStateA(&rp, icon, NULL, 0, 0, IDS_NORMAL, tags);
        BOOL drawn = ReadPixel(&rp, 8, 8) == 1 && ReadPixel(&rp, 8, height) == 0;
        DrawIconStateA(&rp, icon, NULL, 0, 0, IDS_SELECTED, tags);
        drawn &= ReadPixel(&rp, width - 1, height - 1) == 2 &&
            ReadPixel(&rp, 8, height) == 0;
        bug("PLANAR ICON: layout %ld Chip bytes, drawn %ld\n", cost, (LONG)drawn);
        if (!drawn || cost >= plane || !LayoutIconA(icon, NULL, NULL))
            goto done;
    }
    ok = TRUE;
done:
    if (icon)
        FreeDiskObject(icon);
    if (pixels)
        FreeMem(pixels, 4 * plane);
    return ok;
}

int main(void)
{
    struct Screen *screen = LockPubScreen(NULL);
    if (!screen)
        return RETURN_FAIL;
    struct BitMap *bitmap = AllocBitMap(256, 97, 2, BMF_CLEAR, screen->RastPort.BitMap);
    BOOL ok = bitmap && test_images(screen, bitmap);
    if (bitmap)
        FreeBitMap(bitmap);
    UnlockPubScreen(NULL, screen);
    bug("PLANAR ICON TEST: %s\n", ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
