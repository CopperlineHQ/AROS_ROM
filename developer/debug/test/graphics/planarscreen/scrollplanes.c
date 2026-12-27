/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static ULONG copper_value(struct ViewPort *vp, UWORD reg)
{
    struct CopList *list = vp->DspIns;
    UWORD *p = list->CopLStart;
    WORD i;

    for (i = 0; i < list->Count; ++i, p += 2)
        if (p[0] == reg)
            return p[1];
    return ~0UL;
}

static ULONG plane_address(struct ViewPort *vp, UWORD plane)
{
    return (copper_value(vp, 0xe0 + 4 * plane) << 16) |
            copper_value(vp, 0xe2 + 4 * plane);
}

static BOOL custom_flip(ULONG monitor)
{
    struct BitMap bm;
    BOOL ok = FALSE;
    InitBitMap(&bm, 2, 320, 100);
    UBYTE *planes = AllocMem(8000, MEMF_CHIP | MEMF_CLEAR);
    if (!planes)
        return FALSE;
    bm.Planes[0] = planes;
    bm.Planes[1] = planes + 4000;
    struct Screen *s = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_DisplayID, monitor, SA_ShowTitle, FALSE, SA_Width, 320, SA_Height, 100,
        SA_Depth, 2, SA_BitMap, (IPTR)&bm, TAG_DONE);
    if (s) {
        struct ViewPort *v = &s->ViewPort;
        struct BitMap *image = v->RasInfo->BitMap;
        /* Application-supplied planes use the same origin as an ordinary
         * Intuition screen. DIWSTRT is in low-resolution coordinates. */
        ULONG origin = copper_value(v, 0x8e) & 255;
        bug("CUSTOM SCREEN ORIGIN: %lx\n", origin);
        image->Planes[0] = planes + 4000;
        ScrollVPort(v);
        WaitTOF();
        ok = origin == 0x81 && plane_address(v, 0) == (IPTR)(planes + 4000);
        image->Planes[0] = planes;
        ScrollVPort(v);
        WaitTOF();
        ok &= plane_address(v, 0) == (IPTR)planes;
        CloseScreen(s);
    }
    FreeMem(planes, 8000);
    return ok;
}

int main(void)
{
    struct Screen *screen, *back, *front;
    struct ViewPort *vp;
    struct BitMap *legacy;
    PLANEPTR first, second;
    BOOL positioned, flipped, restored, palette, bands = FALSE;
    BOOL held, paired, standalone, accurate, staged, full_only, short_band = FALSE;
    static ULONG frame[2 + 3 * 256];
    ULONG rgb[] = { (2UL << 16) | 1, 0x12000000, 0x34000000, 0x56000000,
                    0xef000000, 0xcd000000, 0xab000000, 0 };
    ULONG readback[6];
    ULONG monitor = (GfxBase->DisplayFlags & NTSC) ? NTSC_MONITOR_ID : PAL_MONITOR_ID;

    if (!(SetChipRev(SETCHIPREV_AA) & GFXF_AA_LISA))
        return RETURN_OK;
    back = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_DisplayID, monitor, SA_ShowTitle, FALSE, SA_Width, 320,
        SA_Height, 200, SA_Depth, 8, TAG_DONE);
    if (!back)
        return RETURN_FAIL;
    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_DisplayID, monitor | LORESSDBL_KEY, SA_ShowTitle, FALSE,
        SA_Left, 80, SA_Top, 24, SA_Width, 160, SA_Height, 100, SA_Depth, 8, TAG_DONE);
    if (!screen)
    {
        CloseScreen(back);
        return RETURN_FAIL;
    }
    vp = &screen->ViewPort;
    legacy = vp->RasInfo->BitMap;
    first = legacy->Planes[0];
    second = legacy->Planes[1];

    /* A narrow screen's positive left edge locates the display window.
     * Moving it must not point the fetch before the first bitmap row. */
    ScrollVPort(vp);
    WaitTOF();
    positioned = (copper_value(vp, 0x8e) & 255) == 0x81 + 80 &&
                 plane_address(vp, 0) == (IPTR)first;

    screen->BitMap_OBSOLETE.Planes[0] = second;
    ScrollVPort(vp);
    WaitTOF();
    BOOL snapshot = plane_address(vp, 0) == (IPTR)first;
    screen->BitMap_OBSOLETE.Planes[0] = first;

    /* Only the bitmap selected by RasInfo supplies the new frame. */
    SetRGB4(vp, 1, 0x0a, 0x0b, 0x0c);
    legacy->Planes[0] = second;
    legacy->Planes[1] = first;
    ScrollVPort(vp);
    palette = copper_value(vp, 0x182) == 0xabc;
    WaitTOF();
    flipped = plane_address(vp, 0) == (IPTR)second &&
              plane_address(vp, 1) == (IPTR)first;

    /* A player can stage the next palette and plane addresses, then
     * spend a field updating sprites before publishing the frame. */
    LoadRGB32(vp, rgb);
    legacy->Planes[0] = first;
    legacy->Planes[1] = second;
    WaitTOF();
    WaitTOF();
    held = copper_value(vp, 0x182) == 0xabc &&
           plane_address(vp, 0) == (IPTR)second;
    ScrollVPort(vp);
    paired = copper_value(vp, 0x182) == 0x135 &&
             copper_value(vp, 0x184) == 0xeca &&
             plane_address(vp, 0) == (IPTR)first;
    legacy->Planes[0] = second;
    legacy->Planes[1] = first;
    ScrollVPort(vp);
    SetRGB4(vp, 1, 4, 5, 6);
    WaitTOF();
    WaitTOF();
    standalone = copper_value(vp, 0x182) == 0x456 &&
                 plane_address(vp, 0) == (IPTR)second;
    GetRGB32(vp->ColorMap, 1, 2, readback);
    accurate = readback[0] == 0x44444444 && readback[1] == 0x55555555 &&
               readback[2] == 0x66666666 && readback[3] == 0xefefefef &&
               readback[4] == 0xcdcdcdcd && readback[5] == 0xabababab;
    bug("SCROLL COLORS TEST: held %ld, paired %ld, palette only %ld, readback %ld\n",
        (LONG)held, (LONG)paired, (LONG)standalone, (LONG)accurate);

    /* A whole palette may finish just as the interrupt arrives, before
     * the player has written even the first plane pointer. */
    frame[0] = 256UL << 16;
    frame[4] = 0xff000000;
    LoadRGB32(vp, frame);
    WaitTOF();
    staged = copper_value(vp, 0x182) == 0x456;
    legacy->Planes[0] = first;
    legacy->Planes[1] = second;
    ScrollVPort(vp);
    staged &= copper_value(vp, 0x182) == 0xf00;
    legacy->Planes[0] = second;
    legacy->Planes[1] = first;
    ScrollVPort(vp);
    frame[5] = 0xff000000;
    LoadRGB32(vp, frame);
    WaitTOF();
    WaitTOF();
    full_only = copper_value(vp, 0x182) == 0xff0;
    bug("FRAME PALETTE TEST: staged %ld, standalone %ld\n",
        (LONG)staged, (LONG)full_only);
    legacy->Planes[0] = first;
    legacy->Planes[1] = second;
    ScrollVPort(vp);
    WaitTOF();
    restored = plane_address(vp, 0) == (IPTR)first &&
               plane_address(vp, 1) == (IPTR)second;
    bug("SCROLL PLANES TEST: positioned %ld, flipped %ld, restored %ld, palette %ld, start %lx, first %lx, copper %lx\n",
        (LONG)positioned, (LONG)flipped, (LONG)restored, (LONG)palette, copper_value(vp, 0x8e),
        (ULONG)first, plane_address(vp, 0));
    /* The scan-doubled band must end before the next screen's Copper
     * reload. The preceding 24-line band must retain its 12-line title. */
    front = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_DisplayID, monitor, SA_ShowTitle, FALSE, SA_Top, 180,
        SA_Width, 320, SA_Height, 200, SA_Depth, 8, TAG_DONE);
    if (front)
    {
        ULONG top = copper_value(&back->ViewPort, 0x8e) >> 8;
        ULONG end = copper_value(&back->ViewPort, 0x90) >> 8;
        ULONG stop = (copper_value(vp, 0x90) >> 8) | (copper_value(vp, 0x1e4) & 0x700);
        ULONG next = copper_value(&front->ViewPort, 0x8e) >> 8;
        bands = end >= top + 12 && stop < next && stop > top + 100;
        bug("SCROLL BANDS TEST: top %lu, end %lu, video stop %lu, next %lu, pass %ld\n",
            top, end, stop, next, (LONG)bands);
        CloseScreen(front);
    }
    /* A short foreground strip below a taller screen must not cause
     * the middle viewport to be hidden. Test the live Copper positions. */
    WORD requested = monitor == PAL_MONITOR_ID ? 211 : 170;
    front = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_DisplayID, monitor | HIRES_KEY, SA_ShowTitle, FALSE,
        SA_Top, requested, SA_Width, 640, SA_Height, 50, SA_Depth, 2, TAG_DONE);
    if (front)
    {
        ULONG top = copper_value(&back->ViewPort, 0x8e) >> 8;
        ULONG start = (copper_value(&front->ViewPort, 0x8e) >> 8) |
                      ((copper_value(&front->ViewPort, 0x1e4) & 7) << 8);
        ULONG stop = (copper_value(vp, 0x90) >> 8) | (copper_value(vp, 0x1e4) & 0x700);
        short_band = front->TopEdge == requested && start == top + requested &&
                     stop > top + 100 && stop < start;
        bug("SHORT BAND TEST: requested %ld, actual %ld, middle stop %lu, start %lu, pass %ld\n",
            (LONG)requested, (LONG)front->TopEdge, stop, start, (LONG)short_band);
        CloseScreen(front);
    }
    CloseScreen(screen);
    CloseScreen(back);
    BOOL custom = custom_flip(monitor);
    bug("SCROLL SOURCE TEST: snapshot ignored %ld, custom flip %ld\n",
        (LONG)snapshot, (LONG)custom);
    return snapshot && custom && positioned && flipped && restored && palette && held && paired &&
           standalone && accurate && staged && full_only && bands && short_band ?
           RETURN_OK : RETURN_FAIL;
}
