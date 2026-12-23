/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Rebuild a classic BitMap whose address stays fixed while its depth,
    dimensions and plane addresses change. Native copper checks verify
    the display layout, rather than just the caller's modified structure.
*/
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <intuition/screens.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/monitor.h>
#include <exec/memory.h>
#include <string.h>

static ULONG failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    if (!okay)
    {
        bug("CLASSIC VIEWPORT FAIL: %s\n", what);
        failures++;
    }
}

static LONG coppermove(struct ViewPort *vp, UWORD reg)
{
    struct CopList *cl = vp->DspIns;
    UWORD *p;
    ULONG i;

    if (!cl || !cl->CopLStart)
        return -1;
    p = cl->CopLStart;
    for (i = 0; i < (ULONG)cl->MaxCount; i++, p += 2)
    {
        if (p[0] == 0xffff && p[1] == 0xfffe)
            break;
        if (p[0] == reg)
            return p[1];
    }
    return -1;
}

static void rebuild(struct Screen *screen, struct BitMap *bitmap)
{
    check(MakeScreen(screen) == 0 && RethinkDisplay() == 0, "rebuild classic bitmap");
    {
        LONG con0 = coppermove(&screen->ViewPort, 0x100);
        LONG hi = coppermove(&screen->ViewPort, 0xe0);
        LONG lo = coppermove(&screen->ViewPort, 0xe2);

        check(con0 >= 0 && ((con0 >> 12) & 7) == bitmap->Depth,
              "copper uses current bitmap depth");
        check(hi >= 0 && lo >= 0 &&
              (((ULONG)hi << 16) | lo) == (ULONG)bitmap->Planes[0],
              "copper uses current plane address");
    }
}

struct PaletteUpdate {
    struct ViewPort *vp;
    UWORD colors[32];
    volatile BOOL done;
};

static AROS_INTH1(update_palette, struct PaletteUpdate *, update)
{
    AROS_INTFUNC_INIT

    if (!update->done)
    {
        LoadRGB4(update->vp, update->colors, 32);
        update->done = TRUE;
    }
    return 0;

    AROS_INTFUNC_EXIT
}

static void interrupt_palette(struct ViewPort *vp)
{
    struct PaletteUpdate update = { .vp = vp };
    struct Interrupt irq = {0};
    ULONG rgb[3];

    update.colors[1] = 0x123;
    update.colors[31] = 0xc5a;
    irq.is_Code = (APTR)update_palette;
    irq.is_Data = &update;
    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Name = "RGB4 VBlank test";
    AddIntServer(INTB_VERTB, &irq);
    for (int i = 0; i < 5 && !update.done; ++i)
        WaitTOF();
    RemIntServer(INTB_VERTB, &irq);
    WaitTOF();
    WaitTOF();
    GetRGB32(vp->ColorMap, 31, 1, rgb);
    check(update.done && rgb[0] == 0xcccccccc && rgb[1] == 0x55555555 &&
          rgb[2] == 0xaaaaaaaa, "VBlank writes both nibbles of the last pen");
    check(coppermove(vp, 0x182) == 0x123 && coppermove(vp, 0x1be) == 0xc5a,
          "VBlank publishes the packed palette to the display");
}

static void lazy_user_copper(struct Screen *screen)
{
    struct UCopList *ucl = AllocMem(sizeof(*ucl), MEMF_PUBLIC | MEMF_CLEAR);

    check(ucl != NULL, "allocate user copper header");
    if (!ucl)
        return;
    CWait(ucl, 0, 0);
    check(ucl->FirstCopList && ucl->CopList && ucl->CopList->CopIns,
          "initialize user copper without CINIT");
    if (!ucl->FirstCopList || !ucl->CopList || !ucl->CopList->CopIns)
    {
        FreeCopList(ucl->FirstCopList);
        FreeMem(ucl, sizeof(*ucl));
        return;
    }
    CBump(ucl);
    CWait(ucl, screen->Height / 2, 0);
    CBump(ucl);
    CMove(ucl, (APTR)0x00dff09c, 0x8010);
    CBump(ucl);
    CWait(ucl, 10000, 0xff);
    CBump(ucl);

    Forbid();
    screen->ViewPort.UCopIns = ucl;
    Permit();
    check(MakeScreen(screen) == 0 && RethinkDisplay() == 0,
          "rebuild display with lazily initialized user copper");
    check(coppermove(&screen->ViewPort, 0x9c) == 0x8010,
          "display copper retains the requested interrupt");
    /* FreeVPortCopLists during CloseScreen owns the attached header/lists. */
}

/* The display copper instruction that moves value to reg. */
static UWORD *copperfind(struct ViewPort *vp, UWORD reg, UWORD value)
{
    struct CopList *cl = vp->DspIns;
    UWORD *p;
    ULONG i;

    if (!cl || !cl->CopLStart)
        return NULL;
    p = cl->CopLStart;
    for (i = 0; i < (ULONG)cl->MaxCount; i++, p += 2)
    {
        if (p[0] == 0xffff && p[1] == 0xfffe)
            break;
        if (p[0] == reg && p[1] == value && p != cl->CopLStart)
            return p;
    }
    return NULL;
}

/*
 * A CWait() line is relative to the ViewPort, while its horizontal
 * position is a raw beam position: the WAIT must keep both intact. Lines
 * from 256 on also need a wait for the end of line 255 first.
 */
static void user_copper_waits(void)
{
    BOOL pal = (GfxBase->DisplayFlags & PAL) != 0;
    struct Screen *screen = OpenScreenTags(NULL, SA_Width, 320,
        SA_Height, pal ? 256 : 200, SA_Depth, 1, SA_Type, CUSTOMSCREEN,
        SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct UCopList *ucl = NULL;
    UWORD *p;

    check(screen != NULL, "open user copper wait screen");
    if (!screen)
        return;
    ucl = AllocMem(sizeof(*ucl), MEMF_PUBLIC | MEMF_CLEAR);
    if (!ucl || !UCopperListInit(ucl, 5))
    {
        check(FALSE, "allocate user copper wait list");
        if (ucl)
            FreeMem(ucl, sizeof(*ucl));
        CloseScreen(screen);
        return;
    }
    /* Moves to the copper no-op register mark the waits. */
    CWait(ucl, 50, 0x40);
    CBump(ucl);
    CMove(ucl, (APTR)0x00dff1fe, 0x1234);
    CBump(ucl);
    if (pal)
    {
        CWait(ucl, 256 - STANDARD_VIEW_Y, 0);
        CBump(ucl);
        CMove(ucl, (APTR)0x00dff1fe, 0x5678);
        CBump(ucl);
    }
    CWait(ucl, 10000, 0xff);
    CBump(ucl);

    Forbid();
    screen->ViewPort.UCopIns = ucl;
    Permit();
    check(MakeScreen(screen) == 0 && RethinkDisplay() == 0,
          "rebuild display with user copper waits");

    p = copperfind(&screen->ViewPort, 0x1fe, 0x1234);
    check(p && p[-2] == (((STANDARD_VIEW_Y + 50) << 8) | 0x41) && p[-1] == 0xfffe,
          "user copper wait keeps its line and horizontal position");
    if (pal)
    {
        p = copperfind(&screen->ViewPort, 0x1fe, 0x5678);
        check(p && p > screen->ViewPort.DspIns->CopLStart + 2 &&
              p[-4] == 0xffdf && p[-3] == 0xfffe &&
              p[-2] == 0x0001 && p[-1] == 0xfffe,
              "user copper wait for line 256 follows the end of line 255");
    }
    bug("CLASSIC VIEWPORT USER COPPER WAITS: %s\n", pal ? "PAL" : "NTSC");
    CloseScreen(screen);
}

int main(void)
{
    struct Screen *screen = NULL;
    struct Screen *ordinary = NULL;
    struct ScreenBuffer *original_buffer = NULL, *other_buffer = NULL;
    struct BitMap bitmap;
    struct BitMap other;
    struct BitMap drawing_before;
    struct BitMap *display;
    PLANEPTR planes[7] = {0};
    ULONG i;

    InitBitMap(&bitmap, 6, 320, 100);
    for (i = 0; i < 7; i++)
    {
        planes[i] = AllocRaster(320, 100);
        if (!planes[i])
        {
            check(FALSE, "allocate test planes");
            goto end;
        }
        memset(planes[i], i >= 3 ? 0xff : 0, RASSIZE(320, 100));
        if (i < 6)
            bitmap.Planes[i] = planes[i];
    }
    screen = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 100,
        SA_Depth, 6, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_ShowTitle, FALSE, SA_BitMap, (IPTR)&bitmap, TAG_DONE);
    if (!screen)
    {
        check(FALSE, "open test screen");
        goto end;
    }
    drawing_before = bitmap;
    display = &screen->BitMap_OBSOLETE;
    check(screen->ViewPort.RasInfo->BitMap == display,
          "raw custom screen displays its embedded bitmap header");
    check(screen->RastPort.BitMap == display,
          "raw custom drawing uses the embedded bitmap header");
    rebuild(screen, display);
    /* A classic program can switch to half-bright on an existing
     * six-plane viewport without replacing the screen's display ID. */
    LONG con2 = coppermove(&screen->ViewPort, 0x104);
    if (con2 >= 0 && (con2 & 0x0200))
    {
        screen->ViewPort.Modes |= EXTRA_HALFBRITE;
        rebuild(screen, display);
        con2 = coppermove(&screen->ViewPort, 0x104);
        check(con2 >= 0 && !(con2 & 0x0200), "enable half-bright for pens 32-63");
        screen->ViewPort.Modes &= ~EXTRA_HALFBRITE;
        rebuild(screen, display);
        con2 = coppermove(&screen->ViewPort, 0x104);
        check(con2 >= 0 && (con2 & 0x0200), "restore independent AGA pens");
    }
    interrupt_palette(&screen->ViewPort);
    lazy_user_copper(screen);

    /* Legacy drawing code may replace plane pointers through RastPort.
     * That must change the displayed bitmap without changing the caller's
     * original header, as on Kickstart. */
    screen->RastPort.BitMap->Planes[0] = planes[6];
    rebuild(screen, screen->RastPort.BitMap);
    check(display->Planes[0] == planes[6],
          "drawing plane changes reach the display header");
    screen->RastPort.BitMap->Planes[0] = planes[0];
    rebuild(screen, display);
    display->Depth = 5;
    rebuild(screen, display);
    display->Depth = 3;
    rebuild(screen, display);
    display->Depth = 6;
    rebuild(screen, display);
    display->Depth = 3;
    display->Planes[0] = planes[6];
    rebuild(screen, display);
    display->Planes[0] = planes[0];
    rebuild(screen, display);
    check(memcmp(&bitmap, &drawing_before, sizeof(bitmap)) == 0,
          "legacy display changes preserve the caller's original bitmap");

    /* Explicit pointer swaps select the display header. Later embedded
     * edits must not override that choice or alias the drawing buffers. */
    screen->ViewPort.RasInfo->BitMap = &bitmap;
    bitmap.Depth = 6;
    rebuild(screen, &bitmap);
    other = bitmap;
    other.Planes[0] = planes[6];
    screen->ViewPort.RasInfo->BitMap = &other;
    rebuild(screen, &other);
    display->Depth = 5;
    rebuild(screen, &other);
    check(screen->ViewPort.RasInfo->BitMap == &other,
          "embedded edits do not override an explicit display pointer");
    check(bitmap.Planes[0] == planes[0] && other.Planes[0] == planes[6],
          "drawing buffers keep distinct plane addresses");
    screen->ViewPort.RasInfo->BitMap = &bitmap;
    bitmap.Depth = 3;
    rebuild(screen, &bitmap);

    other.Depth = 3;
    original_buffer = AllocScreenBuffer(screen, &bitmap, 0);
    other_buffer = AllocScreenBuffer(screen, &other, 0);
    check(original_buffer && other_buffer, "allocate caller-owned screen buffers");
    if (original_buffer && other_buffer)
    {
        check(ChangeScreenBuffer(screen, other_buffer), "select alternate screen buffer");
        rebuild(screen, &other);
        check(screen->ViewPort.RasInfo->BitMap == &other &&
              screen->RastPort.BitMap == &other,
              "screen-buffer swap selects both display and drawing header");
        check(ChangeScreenBuffer(screen, original_buffer), "restore original screen buffer");
        rebuild(screen, &bitmap);
        check(screen->ViewPort.RasInfo->BitMap == &bitmap &&
              screen->RastPort.BitMap == &bitmap,
              "screen-buffer restore retains the selected header");
    }

    user_copper_waits();

    ordinary = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 100,
        SA_Depth, 3, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_ShowTitle, FALSE, TAG_DONE);
    check(ordinary != NULL, "open ordinary managed screen");
    if (ordinary)
    {
        check(ordinary->ViewPort.RasInfo->BitMap == ordinary->RastPort.BitMap,
              "ordinary managed screens retain their original display header");
        check(MakeScreen(ordinary) == 0 && RethinkDisplay() == 0,
              "rebuild ordinary managed screen");
        CloseScreen(ordinary);
        ordinary = NULL;
    }
    bug("CLASSIC VIEWPORT READY: depth %lu, retained higher planes\n", (unsigned long)bitmap.Depth);
    Delay(250);
end:
    if (ordinary) CloseScreen(ordinary);
    if (other_buffer) FreeScreenBuffer(screen, other_buffer);
    if (original_buffer) FreeScreenBuffer(screen, original_buffer);
    if (screen)
    {
        CloseScreen(screen);
    }
    for (i = 0; i < 7; i++)
        if (planes[i])
            FreeRaster(planes[i], 320, 100);
    bug("CLASSIC VIEWPORT TEST: %lu failures\n", (unsigned long)failures);
    return failures ? 20 : 0;
}
