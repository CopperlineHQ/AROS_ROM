/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <intuition/pointerclass.h>
#include <intuition/screens.h>
#include <proto/intuition.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <string.h>

static ULONG failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    if (!okay)
    {
        bug("MERGED VIEW FAIL: %s\n", what);
        failures++;
    }
}

/* Applications can edit the merged Copper program before its first display.
 * Litil Divil locates its own moves after a late WAIT this way. */
static UWORD *find_move(struct cprlist *list, UWORD reg, UWORD value)
{
    UWORD *p;
    WORD i;

    if (!list || !list->start || !(TypeOfMem(list->start) & MEMF_CHIP))
        return NULL;
    for (i = 0, p = list->start; i < list->MaxCount; ++i, p += 2)
    {
        if (p[0] == 0xffff && p[1] == 0xfffe)
            break;
        if (p[0] == reg && p[1] == value)
            return p;
    }
    return NULL;
}

/* A 352-pixel row leaves one more 32-bit fetch after the 320 visible
 * pixels. The last fetch must occupy the end of the line before a late
 * Copper WAIT wraps the vertical counter. */
static BOOL full_row(struct cprlist *list)
{
    UWORD *p = list->start;
    WORD i;
    UWORD start = 0, stop = 0, window = 0, modulo = 0xffff;

    for (i = 0; i < list->MaxCount; ++i, p += 2)
    {
        if (p[0] == 0xffff && p[1] == 0xfffe)
            break;
        switch (p[0])
        {
            case 0x008e: window = p[1]; break;
            case 0x0092: start = p[1]; break;
            case 0x0094: stop = p[1]; break;
            case 0x0108: modulo = p[1]; break;
        }
    }
    bug("MERGED VIEW: window %lx, fetch %lx..%lx, modulo %ld\n",
        (ULONG)window, (ULONG)start, (ULONG)stop, (LONG)modulo);
    return window == 0x2c81 && start == 0x38 && stop == 0xd8 && modulo == 0;
}

static UWORD *reg_word(struct cprlist *list, UWORD reg)
{
    WORD i;
    if (list && list->start)
        for (i = 0; i < list->MaxCount && list->start[i * 2] != 0xffff; ++i)
            if (list->start[i * 2] == reg)
                return &list->start[i * 2 + 1];
    return NULL;
}

static ULONG plane_address(struct cprlist *list)
{
    UWORD *hi = reg_word(list, 0xe0), *lo = reg_word(list, 0xe2);
    return hi && lo ? ((ULONG)*hi << 16) | *lo : 0;
}

static void check_scroll(struct View *view)
{
    struct ViewPort *vp = view->ViewPort;
    UWORD *longStart = reg_word(view->LOFCprList, 0x8e);
    UWORD *shortStart = reg_word(view->SHFCprList, 0x8e);
    UWORD before = longStart ? *longStart : 0;
    UWORD shortBefore = shortStart ? *shortStart : 0;

    vp->DyOffset = view->SHFCprList ? 12 : 6;
    ScrollVPort(vp);
    WaitTOF();
    WaitTOF();
    check(longStart && *longStart == before + 0x600 &&
          (!view->SHFCprList || (shortStart && *shortStart == shortBefore + 0x600)),
          "ScrollVPort moves both displayed fields");
    vp->DyOffset = 0;
    ScrollVPort(vp);
    WaitTOF();
    WaitTOF();
}

static void check_flip(struct View *view, struct BitMap *original, WORD width)
{
    struct ViewPort *vp = view->ViewPort;
    struct BitMap other = *original;
    UWORD *color = reg_word(view->LOFCprList, 0x182);
    UWORD *shortColor = reg_word(view->SHFCprList, 0x182);
    ULONG address = plane_address(view->LOFCprList);
    ULONG shortAddress = plane_address(view->SHFCprList);

    other.Planes[0] = AllocRaster(width, vp->DHeight);
    if (!other.Planes[0] || !color)
    {
        check(FALSE, "prepare second bitmap");
        if (other.Planes[0]) FreeRaster(other.Planes[0], width, vp->DHeight);
        return;
    }
    *color = 0xff0;
    if (shortColor) *shortColor = 0x0ff;
    ChangeVPBitMap(vp, &other, NULL);
    WaitTOF();
    WaitTOF();
    check(find_move(view->LOFCprList, 0x182, 0xff0) &&
          (!view->SHFCprList || find_move(view->SHFCprList, 0x182, 0x0ff)),
          "bitmap flip preserves edited colors");
    check(find_move(view->LOFCprList, 0x1fe, 0x4321) &&
          (!view->SHFCprList || find_move(view->SHFCprList, 0x1fe, 0x5678)),
          "bitmap flip preserves edited user instructions");
    check(plane_address(view->LOFCprList) - (IPTR)other.Planes[0] == address - (IPTR)original->Planes[0] &&
          (!view->SHFCprList || plane_address(view->SHFCprList) - (IPTR)other.Planes[0] ==
           shortAddress - (IPTR)original->Planes[0]), "bitmap flip updates both plane addresses");
    ChangeVPBitMap(vp, original, NULL);
    WaitTOF();
    WaitTOF();
    FreeRaster(other.Planes[0], width, vp->DHeight);
}

static void check_sprite(struct View *view, struct Window *win)
{
    struct BitMap *image = AllocBitMap(64, 16, 2, BMF_CLEAR, NULL);
    Object *pointer = image ? NewObject(NULL, "pointerclass", POINTERA_BitMap, (IPTR)image,
                                        POINTERA_WordWidth, 4, TAG_DONE) : NULL;
    UWORD *lof = reg_word(view->LOFCprList, 0x1fc);
    UWORD *shf = reg_word(view->SHFCprList, 0x1fc);
    if (pointer && win && lof)
    {
        UWORD planes = *lof & 3;
        SetWindowPointer(win, WA_Pointer, (IPTR)pointer, TAG_DONE);
        WaitTOF();
        WaitTOF();
        check(GfxBase->ActiView == view && (*lof & 15) == (planes | 12) &&
              (!view->SHFCprList || (shf && (*shf & 15) == (planes | 12))),
              "wide sprite reaches both merged fields without changing plane fetch");
        SetWindowPointer(win, TAG_DONE);
        WaitTOF();
        WaitTOF();
        check((*lof & 15) == planes && (!shf || (*shf & 15) == planes),
              "restore normal sprite width in both fields");
    }
    else
        check(FALSE, "prepare sprite width check");
    if (pointer) DisposeObject(pointer);
    if (image) FreeBitMap(image);
}

static void merged_view(BOOL lace, BOOL late, struct Window *win)
{
    struct View view, *saved = GfxBase->ActiView;
    struct ViewPort vp;
    struct RasInfo ri = {0};
    struct BitMap bitmap;
    struct UCopList *user;
    UWORD *marker, *shortMarker;
    BOOL wide = !lace && (GfxBase->ChipRevBits0 & GFXF_AA_LISA);
    WORD width = wide ? 352 : 320;
    WORD height = 256;

    InitView(&view);
    InitVPort(&vp);
    view.ViewPort = &vp;
    view.Modes = vp.Modes = lace ? LACE : 0;
    vp.DWidth = 320;
    vp.DHeight = lace ? 2 * height : height;
    vp.RasInfo = &ri;
    ri.BitMap = &bitmap;
    InitBitMap(&bitmap, 1, width, vp.DHeight);
    bitmap.Planes[0] = AllocRaster(width, vp.DHeight);
    vp.ColorMap = GetColorMap(32);
    user = AllocMem(sizeof(*user), MEMF_PUBLIC | MEMF_CLEAR);
    if (!bitmap.Planes[0] || !vp.ColorMap || !user || !UCopperListInit(user, 4))
    {
        check(FALSE, "allocate classic view");
        goto done;
    }
    vp.ColorMap->VPModeID = PAL_MONITOR_ID | vp.Modes;
    vp.ColorMap->NormalDisplayInfo = FindDisplayInfo(vp.ColorMap->VPModeID);
    memset(bitmap.Planes[0], 0, RASSIZE(width, vp.DHeight));
    CWait(user, height - 2, 0x32);
    CBump(user);
    CMove(user, (APTR)0xdff1fe, 0x1234);
    CBump(user);
    CWait(user, 10000, 0xff);
    CBump(user);
    /* Fields of Glory attaches its user list between MakeVPort and MrgCop. */
    vp.UCopIns = late ? NULL : user;
    ULONG result = MakeVPort(&view, &vp);
    vp.UCopIns = user;
    if (result != MVP_OK)
    {
        check(FALSE, "prepare classic viewport");
        goto done;
    }
    if (MrgCop(&view))
    {
        check(FALSE, late ? "merge user list attached after MakeVPort" :
                            "merge classic view");
        goto done;
    }
    /* Merging the same source twice must not lose the old buffers. */
    if (view.LOFCprList)
    {
        ULONG before;
        BOOL stable;

        Forbid();
        before = AvailMem(MEMF_CHIP);
        stable = !MrgCop(&view) && AvailMem(MEMF_CHIP) >= before;
        Permit();
        check(stable, "repeated merge retains available Chip RAM");
    }
    marker = find_move(view.LOFCprList, 0x01fe, 0x1234);
    shortMarker = find_move(view.SHFCprList, 0x01fe, 0x1234);
    check(marker != NULL, "merged long field contains user move before LoadView");
    check(lace ? shortMarker != NULL : !view.SHFCprList, "merged short field matches interlace");
    if (marker && (!lace || shortMarker))
    {
        if (wide)
            check(full_row(view.LOFCprList), "wide AGA row fetches through the last slot");
        marker[1] = 0x4321;
        if (shortMarker)
            shortMarker[1] = 0x5678;
        SetRGB4(&vp, 1, 0, 0, 15);
        LoadView(&view);
        WaitTOF();
        WaitTOF();
        check(GfxBase->LOFlist == view.LOFCprList->start && marker[1] == 0x4321,
              "long field displays the caller's edit");
        check(lace ? GfxBase->SHFlist == view.SHFCprList->start && shortMarker[1] == 0x5678
                   : GfxBase->SHFlist == GfxBase->LOFlist, "short field preserves edits");
        check(find_move(view.LOFCprList, 0x182, 0x00f) &&
              (!lace || find_move(view.SHFCprList, 0x182, 0x00f)),
              "color set between merge and first display");
        if (GfxBase->ChipRevBits0 & GFXF_AA_LISA)
            check_sprite(&view, win);
        check_scroll(&view);
        check(marker[1] == 0x4321, "scroll preserves user instructions");
        check_flip(&view, &bitmap, width);
        marker = find_move(view.LOFCprList, 0x01fe, 0x4321);
        SetRGB4(&vp, 1, 0x0a, 0x05, 0x0f);
        WaitTOF();
        WaitTOF();
        check(find_move(view.LOFCprList, 0x0182, 0x0a5f) &&
              (!lace || find_move(view.SHFCprList, 0x0182, 0x0a5f)),
              "palette changes reach the displayed fields");
        check(marker && marker[1] == 0x4321, "palette change leaves the user move intact");
        check(!MrgCop(&view) && find_move(view.LOFCprList, 0x0182, 0x0a5f),
              "merging the displayed view preserves its current palette");
        LoadView(saved);
        WaitTOF();
        WaitTOF();
    }
done:
    if (vp.DspIns)
        FreeVPortCopLists(&vp);
    else if (user)
    {
        FreeCopList(user->FirstCopList);
        FreeMem(user, sizeof(*user));
    }
    /* FreeVPortCopLists owns the source, FreeCprList owns the result. */
    if (view.LOFCprList)
        check(find_move(view.LOFCprList, 0x01fe, 0x1234) != NULL,
              "merged program survives freeing the viewport");
    FreeCprList(view.LOFCprList);
    FreeCprList(view.SHFCprList);
    if (vp.ColorMap)
        FreeColorMap(vp.ColorMap);
    if (bitmap.Planes[0])
        FreeRaster(bitmap.Planes[0], width, vp.DHeight);
}

int main(void)
{
    SetChipRev(SETCHIPREV_AA);
    struct Screen *screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN,
        SA_Depth, 2, SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct Window *win = screen ? OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Borderless, TRUE, WA_Activate, TRUE, TAG_DONE) : NULL;
    merged_view(FALSE, FALSE, win);
    merged_view(TRUE, FALSE, win);
    merged_view(FALSE, TRUE, win);
    merged_view(TRUE, TRUE, win);
    if (win) CloseWindow(win);
    if (screen) CloseScreen(screen);
    bug("MERGED VIEW TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
