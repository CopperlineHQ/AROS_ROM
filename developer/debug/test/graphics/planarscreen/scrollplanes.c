/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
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

int main(void)
{
    struct Screen *screen, *back, *front;
    struct ViewPort *vp;
    struct BitMap *legacy;
    PLANEPTR first, second;
    BOOL positioned, flipped, restored, palette, bands = FALSE;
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
    legacy = &screen->BitMap_OBSOLETE;
    first = legacy->Planes[0];
    second = legacy->Planes[1];

    /* A narrow screen's positive left edge locates the display window.
     * Moving it must not point the fetch before the first bitmap row. */
    ScrollVPort(vp);
    WaitTOF();
    positioned = (copper_value(vp, 0x8e) & 255) == 0x81 + 80 &&
                 plane_address(vp, 0) == (IPTR)first;

    /* Old players exchange frame addresses in the embedded screen header
     * without changing the viewport's position or transferring ownership. */
    SetRGB4(vp, 1, 0x0a, 0x0b, 0x0c);
    legacy->Planes[0] = second;
    legacy->Planes[1] = first;
    ScrollVPort(vp);
    palette = copper_value(vp, 0x182) == 0xabc;
    WaitTOF();
    flipped = plane_address(vp, 0) == (IPTR)second &&
              plane_address(vp, 1) == (IPTR)first;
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
    CloseScreen(screen);
    CloseScreen(back);
    return positioned && flipped && restored && palette && bands ? RETURN_OK : RETURN_FAIL;
}
