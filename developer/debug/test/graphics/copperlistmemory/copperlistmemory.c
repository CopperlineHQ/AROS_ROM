/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <intuition/pointerclass.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

#define USER_MOVES 610
#define COLOR_REGISTER 0x0182
#define SPRITE_FETCH_MASK 0x000c

static BOOL check_frame_list(struct Screen *screen, BOOL lace)
{
    struct CopList *list = screen->ViewPort.DspIns;
    BOOL result = list && list->CopLStart && (!lace || list->CopSStart) &&
                  list->Count > 0 && list->MaxCount >= list->Count && list->MaxCount <= 96;

    bug("COPPER STORAGE: %s capacity %ld instructions, screen ready %ld\n",
        lace ? "interlaced" : "progressive", list ? (LONG)list->MaxCount : 0, (LONG)result);
    return result;
}

static BOOL check_user_frame(const struct CopList *list, const UWORD *start, const UWORD *compiled)
{
    ULONG i;

    if (!start || !compiled || compiled < start ||
        start + 2 * list->MaxCount - compiled < 2 * (USER_MOVES + 2))
        return FALSE;

    /* Skip the initial beam WAIT, including its optional wrap marker. */
    while ((compiled[0] & 1) && compiled < start + 2 * list->MaxCount - 2 * (USER_MOVES + 1))
        compiled += 2;
    for (i = 0; i < USER_MOVES; ++i, compiled += 2)
        if (compiled[0] != COLOR_REGISTER || compiled[1] != i)
            return FALSE;
    return TRUE;
}

static BOOL check_user_list(struct Screen *screen)
{
    struct UCopList *user = AllocMem(sizeof(*user), MEMF_PUBLIC | MEMF_CLEAR);
    struct CopList *list;
    ULONG i;

    if (!user)
        return FALSE;
    if (!UCopperListInit(user, 128))
    {
        FreeCopList(user->FirstCopList);
        FreeMem(user, sizeof(*user));
        return FALSE;
    }

    CWait(user, 0, 0);
    CBump(user);
    for (i = 0; i < USER_MOVES; ++i)
    {
        CMove(user, (APTR)COLOR_REGISTER, i);
        CBump(user);
    }
    CWait(user, 10000, 0xff);
    CBump(user);

    screen->ViewPort.UCopIns = user;
    if (MakeScreen(screen) != 0 || RethinkDisplay() != 0)
        return FALSE;
    WaitTOF();

    list = screen->ViewPort.DspIns;
    if (!list || !check_user_frame(list, list->CopLStart, user->FirstCopList->CopLStart) ||
        (list->CopSStart && !check_user_frame(list, list->CopSStart, user->FirstCopList->CopSStart)))
        return FALSE;

    bug("COPPER STORAGE: all %lu user moves reached each display field\n", (ULONG)USER_MOVES);
    return TRUE;
}

static ULONG video_standard(void)
{
    return (GfxBase->DisplayFlags & NTSC) ? NTSC_MONITOR_ID : PAL_MONITOR_ID;
}

static BOOL screen_test(BOOL lace, BOOL user_list)
{
    ULONG rows = video_standard() == PAL_MONITOR_ID ? 256 : 200;
    struct Screen *screen = OpenScreenTags(NULL,
        SA_DisplayID, video_standard() | (lace ? LORESLACE_KEY : LORES_KEY),
        SA_Width, 320, SA_Height, lace ? 2 * rows : rows, SA_Depth, 2,
        SA_ShowTitle, FALSE, TAG_DONE);
    BOOL result;

    if (!screen)
        return FALSE;
    result = check_frame_list(screen, lace);
    if (user_list)
        result &= check_user_list(screen);
    CloseScreen(screen);
    return result;
}

/* FMODE is write-only. Check the actual Copper instructions published by
 * graphics.library before and after a program blanks the OS display. */
static WORD initial_fmode(void)
{
    return GfxBase->copinit->fm0[0] == 0x01fc ? GfxBase->copinit->fm0[1] : -1;
}

static BOOL test_aga_blank(const struct CopList *list, BOOL wide_pointer)
{
    struct View *saved = GfxBase->ActiView;
    WORD active = -1, before, blank, restored;
    WORD i;

    if (!saved || !GfxBase->copinit || !list || !list->CopLStart ||
        list->Count > list->MaxCount)
        return FALSE;
    for (i = 0; i < list->Count; ++i)
        if (list->CopLStart[2 * i] == 0x01fc)
            active = list->CopLStart[2 * i + 1] & 3;

    before = initial_fmode();
    LoadView(NULL);
    WaitTOF();
    WaitTOF();
    blank = initial_fmode();
    LoadView(saved);
    WaitTOF();
    WaitTOF();

    restored = initial_fmode();
    bug("COPPER STORAGE: AGA bitplane fetch %ld, blank FMODE %ld\n",
        (LONG)active, (LONG)blank);
    if (!wide_pointer)
        return active > 0 && blank == 0;
    bug("COPPER STORAGE: wide pointer FMODE before %ld, restored %ld\n",
        (LONG)before, (LONG)restored);
    return active > 0 && blank == 0 && before >= 0 && restored >= 0 &&
           (before & SPRITE_FETCH_MASK) == SPRITE_FETCH_MASK &&
           (restored & SPRITE_FETCH_MASK) == SPRITE_FETCH_MASK;
}

static BOOL test_wide_pointer(struct Screen *screen)
{
    struct BitMap *bitmap = AllocBitMap(64, 16, 2, BMF_CLEAR, NULL);
    struct Window *window;
    struct RastPort rp;
    Object *pointer;
    BOOL result = FALSE;

    if (!bitmap)
        return FALSE;

    InitRastPort(&rp);
    rp.BitMap = bitmap;
    SetRast(&rp, 1);
    SetAPen(&rp, 2);
    RectFill(&rp, 32, 0, 63, 15);
    WaitBlit();
    pointer = NewObject(NULL, "pointerclass", POINTERA_BitMap, (IPTR)bitmap,
                        POINTERA_WordWidth, 4, TAG_DONE);
    if (pointer)
    {
        window = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
            WA_Width, 320, WA_Height, 256, WA_Borderless, TRUE,
            WA_Activate, TRUE, TAG_DONE);
        if (window)
        {
            SetWindowPointer(window, WA_Pointer, (IPTR)pointer, TAG_DONE);
            WaitTOF();
            WaitTOF();
            result = test_aga_blank(screen->ViewPort.DspIns, TRUE);
            CloseWindow(window);
        }
        DisposeObject(pointer);
    }
    FreeBitMap(bitmap);
    return result;
}

/* Check the actual DMA window, first plane address and row stride.
 * Force a 16-bit fetch even on AGA by word-aligning the lores planes
 * without longword alignment. Leave padding for the extra fetch at
 * either end of the bitmap. */
static BOOL check_scroll(WORD width, WORD left, LONG expectedOffset)
{
    struct NewScreen ns = {0};
    struct Screen *screen;
    struct CopList *list;
    WORD i, modulo = -1, evenModulo = -1, fmode = -1;
    UWORD start = 0, stop = 0;
    ULONG address = 0;
    BOOL ok;
    struct BitMap bitmap;
    UBYTE *planes;
    ULONG planeSize, bytes;
    BOOL hires = width == 640;
    BOOL narrow = width == 320;
    WORD span = narrow ? 8 : hires ? 16 : 32;

    InitBitMap(&bitmap, width == 384 ? 6 : 2, width, 240);
    planeSize = bitmap.BytesPerRow * bitmap.Rows;
    bytes = bitmap.Depth * planeSize + 40;
    planes = AllocMem(bytes, MEMF_CHIP | MEMF_CLEAR);
    if (!planes)
        return FALSE;
    for (i = 0; i < bitmap.Depth; ++i)
        bitmap.Planes[i] = planes + (narrow ? 18 : 16) + i * planeSize;
    ns.CustomBitMap = &bitmap;
    ns.Type = CUSTOMSCREEN | CUSTOMBITMAP | SCREENQUIET;
    ns.LeftEdge = left;
    ns.TopEdge = 21;
    ns.Width = width;
    ns.Height = 240;
    ns.Depth = bitmap.Depth;
    ns.ViewModes = hires ? HIRES : width == 384 ? EXTRA_HALFBRITE : 0;
    screen = OpenScreen(&ns);
    if (!screen)
    {
        FreeMem(planes, bytes);
        return FALSE;
    }
    ok = !MakeScreen(screen) && !RethinkDisplay();
    WaitTOF();
    WaitTOF();
    list = screen->ViewPort.DspIns;
    if (list && list->CopLStart && list->Count <= list->MaxCount)
        for (i = 0; i < list->Count; ++i)
        {
            UWORD *move = &list->CopLStart[2 * i];
            switch (move[0])
            {
                case 0x00e0: address |= (ULONG)move[1] << 16; break;
                case 0x00e2: address |= move[1]; break;
                case 0x0092: start = move[1]; break;
                case 0x0094: stop = move[1]; break;
                case 0x0108: modulo = (WORD)move[1]; break;
                case 0x010a: evenModulo = (WORD)move[1]; break;
                case 0x01fc: fmode = move[1] & 3; break;
            }
        }
    bug("COPPER STORAGE: width %ld left %ld plane offset %ld fetch %lx..%lx modulo %ld FMODE %ld\n",
        (LONG)width, (LONG)left, (LONG)(address - (IPTR)bitmap.Planes[0]),
        (ULONG)start, (ULONG)stop, (LONG)modulo, (LONG)fmode);
    ok = ok && screen->LeftEdge == left &&
         address == (IPTR)bitmap.Planes[0] + expectedOffset &&
         (narrow ? (fmode == 0 || fmode == -1) : fmode == 3) &&
         start == (narrow ? 0x28 : 0x18) && stop == (narrow ? 0xc8 : 0xb8) &&
         modulo == evenModulo &&
         (stop - start + span) / (hires ? 2 : 4) + modulo == bitmap.BytesPerRow;
    CloseScreen(screen);
    FreeMem(planes, bytes);
    return ok;
}

static BOOL test_scroll(BOOL aga)
{
    /* The fetch starts earlier in 16-bit lores and AGA hires. At
     * LeftEdge 9 the fine delay also wraps. */
    BOOL ok = check_scroll(320, -9, 0);
    ok &= check_scroll(320, -8, 0);
    ok &= check_scroll(320, 1, -2);
    ok &= check_scroll(320, 4, -2);
    ok &= check_scroll(320, 8, -2);
    ok &= check_scroll(320, 9, -4);
    if (aga)
    {
        ok &= check_scroll(640, 1, -8);
        ok &= check_scroll(640, 4, -8);
        ok &= check_scroll(640, 8, -8);
        ok &= check_scroll(640, 9, -16);
        /* Emerald Mines extends the fetch at the right edge instead. */
        ok &= check_scroll(384, -9, 0);
        ok &= check_scroll(384, 4, 0);
        ok &= check_scroll(384, -57, 8);
    }
    return ok;
}

static BOOL test_aga_screen(void)
{
    struct Screen *screen;
    BOOL result = FALSE;

    SetChipRev(SETCHIPREV_AA);
    screen = OpenScreenTags(NULL,
        SA_DisplayID, video_standard() | LORES_KEY, SA_Width, 320,
        SA_Height, video_standard() == PAL_MONITOR_ID ? 256 : 200,
        SA_Depth, 8, SA_ShowTitle, FALSE, TAG_DONE);

    if (screen)
    {
        struct CopList *list = screen->ViewPort.DspIns;
        unsigned int bank_writes = 0;
        WORD i;

        SetRGB32(&screen->ViewPort, 255, 0xaa000000, 0x55000000, 0xff000000);
        WaitTOF();
        if (list && list->CopLStart && list->Count <= list->MaxCount)
        {
            for (i = 0; i < list->Count; ++i)
                if (list->CopLStart[2 * i] == 0x0106 && (list->CopLStart[2 * i + 1] & 0xe000) == 0xe000)
                    ++bank_writes;
        }
        result = screen->RastPort.BitMap->Depth == 8 && bank_writes >= 2;
        bug("COPPER STORAGE: AGA depth %ld, last palette bank programmed %ld times\n",
            (LONG)screen->RastPort.BitMap->Depth, (LONG)bank_writes);
        result &= test_aga_blank(list, FALSE);
        result &= test_wide_pointer(screen);
        CloseScreen(screen);
    }
    return result;
}

/* Gunship 2000 supplies the source monitor and colour requirements but
 * no explicit dimensions. The local equivalent must retain the geometry. */
static BOOL test_source_mode(void)
{
    ULONG local = video_standard();
    ULONG other = local == PAL_MONITOR_ID ? NTSC_MONITOR_ID : PAL_MONITOR_ID;
    struct TagItem tags[] =
    {
        { BIDTAG_DIPFMustHave, DIPF_IS_DBUFFER | DIPF_IS_SPRITES },
        { BIDTAG_SourceID, other | LORES_KEY },
        { BIDTAG_Depth, 8 },
        { BIDTAG_RedBits, 8 },
        { BIDTAG_GreenBits, 8 },
        { BIDTAG_BlueBits, 8 },
        { TAG_DONE, 0 }
    };
    ULONG mode = BestModeIDA(tags);
    ULONG doubled, hires;

    tags[1].ti_Data = other | LORESSDBL_KEY;
    doubled = BestModeIDA(tags);
    tags[1].ti_Data = other | HIRES_KEY | LORESLACE_KEY;
    hires = BestModeIDA(tags);
    bug("SOURCE MODE: regular %08lx, doubled %08lx, hires lace %08lx\n",
        mode, doubled, hires);
    return mode == (local | LORES_KEY) &&
           doubled == (local | LORESSDBL_KEY) &&
           hires == (local | HIRES_KEY | LORESLACE_KEY);
}

/* Theme Park's CDXL player opens an eight-plane interleaved bitmap.
 * Check both the public geometry and the two successive DMA row steps. */
static BOOL test_scan_double(void)
{
    ULONG standard = video_standard();
    ULONG mode = standard | LORESSDBL_KEY;
    WORD rows = standard == PAL_MONITOR_ID ? 256 : 200;
    struct DimensionInfo dims;
    struct MonitorInfo normal, doubled;
    struct DisplayInfo info;
    struct Screen *screen;
    struct BitMap *bitmap;
    BOOL ok = FALSE;
    WORD first = 0, second = 0;
    UWORD start = 0, stop = 0, fmode = 0, top = 0, bottom = 0;

    if (!GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode) ||
        !GetDisplayInfoData(NULL, (UBYTE *)&info, sizeof(info), DTAG_DISP, mode) ||
        !(info.PropertyFlags & DIPF_IS_SCANDBL) || (info.PropertyFlags & DIPF_IS_LACE) ||
        dims.Nominal.MaxX != 319 || dims.Nominal.MaxY != rows / 2 - 1 || dims.MaxDepth != 8)
        return FALSE;

    /* Both modes use the same physical raster. Rounding down the
     * number of source rows may lose one overscan line. */
    if (!GetDisplayInfoData(NULL, (UBYTE *)&normal, sizeof(normal), DTAG_MNTR,
                            standard | LORES_KEY) ||
        !GetDisplayInfoData(NULL, (UBYTE *)&doubled, sizeof(doubled), DTAG_MNTR, mode) ||
        doubled.TotalRows != (standard == PAL_MONITOR_ID ? STANDARD_PAL_ROWS : STANDARD_NTSC_ROWS) ||
        normal.TotalRows != doubled.TotalRows ||
        doubled.MinRow < normal.MinRow || doubled.MinRow > normal.MinRow + 1)
        return FALSE;

    bitmap = AllocBitMap(320, rows, 8, BMF_DISPLAYABLE | BMF_INTERLEAVED | BMF_CLEAR, NULL);
    if (!bitmap)
        return FALSE;
    screen = OpenScreenTags(NULL, SA_DisplayID, mode, SA_BitMap, (IPTR)bitmap,
        SA_Width, 320, SA_Height, rows, SA_Depth, 8, SA_ShowTitle, FALSE,
        SA_Quiet, TRUE, TAG_DONE);
    if (screen)
    {
        struct CopList *list = screen->ViewPort.DspIns;
        WORD i;
        if (list && list->CopLStart && list->Count <= list->MaxCount)
            for (i = 0; i < list->Count; ++i)
            {
                UWORD *move = &list->CopLStart[2 * i];
                switch (move[0])
                {
                    case 0x008e: top = move[1] >> 8; break;
                    case 0x0090: bottom = move[1] >> 8; break;
                    case 0x0092: start = move[1]; break;
                    case 0x0094: stop = move[1]; break;
                    case 0x0108: first = (WORD)move[1]; break;
                    case 0x010a: second = (WORD)move[1]; break;
                    case 0x01e4: bottom |= move[1] & 0x700; break;
                    case 0x01fc: fmode = move[1]; break;
                }
            }
        bug("SCAN DOUBLE: mode %lx, FMODE %lx, rows %ld, modulo %ld/%ld, stride %ld\n",
            GetVPModeID(&screen->ViewPort), (ULONG)fmode, (LONG)(bottom - top),
            (LONG)first, (LONG)second, (LONG)bitmap->BytesPerRow);
        ok = GetVPModeID(&screen->ViewPort) == mode && (fmode & 0x4003) == 0x4003 &&
             bottom - top == rows && stop >= start &&
             (stop - start + 32) / 4 + first == 0 &&
             second - first == bitmap->BytesPerRow;
        CloseScreen(screen);
    }
    FreeBitMap(bitmap);
    return ok;
}

/* Read the physical display span and fetch mode from the actual Copper
 * program. The screen's bitmap height alone does not describe the DMA. */
static WORD screen_lines(struct Screen *s, UWORD *fmode)
{
    struct CopList *list = s->ViewPort.DspIns;
    UWORD top = 0, bottom = 0;
    *fmode = 0;
    if (!list || !list->CopLStart || list->Count > list->MaxCount)
        return -1;
    for (WORD i = 0; i < list->Count; ++i)
    {
        UWORD *move = &list->CopLStart[2 * i];
        switch (move[0])
        {
            case 0x008e: top = move[1] >> 8; break;
            case 0x0090: bottom = move[1] >> 8; break;
            case 0x01e4: bottom |= move[1] & 0x700; break;
            case 0x01fc: *fmode = move[1]; break;
        }
    }
    return bottom - top;
}

/* This must run before any test enables AGA or opens a deep screen. */
static BOOL shallow_scan(void)
{
    ULONG standard = video_standard();
    WORD rows = standard == PAL_MONITOR_ID ? 256 : 200;
    struct Screen *back, *front;
    WORD lines;
    UWORD fmode;
    BOOL ok;

    back = OpenScreenTags(NULL, SA_DisplayID, standard | LORESSDBL_KEY,
        SA_Width, 320, SA_Height, rows / 2, SA_Depth, 2, SA_Quiet, TRUE, TAG_DONE);
    if (!back) return FALSE;
    lines = screen_lines(back, &fmode);
    bug("SHALLOW SCAN: lines %ld FMODE %lx\n", (LONG)lines, (ULONG)fmode);
    ok = lines == rows && (fmode & 0x4000);
    front = OpenScreenTags(NULL, SA_DisplayID, standard | LORES_KEY,
        SA_Top, 100, SA_Width, 320, SA_Height, 100, SA_Depth, 2,
        SA_Quiet, TRUE, TAG_DONE);
    if (front)
    {
        WaitTOF();
        WaitTOF();
        lines = screen_lines(back, &fmode);
        bug("OVERLAP: front %ld, back %ld lines\n", (LONG)front->TopEdge, (LONG)lines);
        /* Intuition can adjust the requested top by one line. The
         * Copper needs a few lines to switch to the next viewport. */
        WORD edge = front->TopEdge;
        ok &= edge >= 99 && edge <= 100 && lines >= edge - 5 && lines <= edge;
        MoveScreen(front, 0, -20);
        WaitTOF();
        WaitTOF();
        WaitTOF();
        lines = screen_lines(back, &fmode);
        bug("MOVED: front %ld, back %ld lines\n", (LONG)front->TopEdge, (LONG)lines);
        ok &= front->TopEdge == edge - 20 &&
              lines >= front->TopEdge - 5 && lines <= front->TopEdge;
        CloseScreen(front);
        WaitTOF();
        WaitTOF();
        ok &= screen_lines(back, &fmode) == rows;
    }
    else
        ok = FALSE;
    CloseScreen(back);
    return ok;
}

static BOOL automatic_modes(void)
{
    ULONG standard = video_standard();
    WORD rows = standard == PAL_MONITOR_ID ? 256 : 200;
    ULONG empty = BestModeIDA(NULL);
    ULONG depth = BestModeID(BIDTAG_Depth, 8, TAG_DONE);
    ULONG sized = BestModeID(BIDTAG_Depth, 8, BIDTAG_DesiredWidth, 320,
        BIDTAG_DesiredHeight, rows / 2, TAG_DONE);
    BOOL ok = empty != INVALID_ID && depth != INVALID_ID &&
        !((empty | depth) & LORESSDBL_KEY) && sized == (standard | LORESSDBL_KEY);

    bug("BEST MODE: empty %lx depth %lx sized %lx\n", empty, depth, sized);
    for (WORD i = 0; i < 3; ++i)
    {
        WORD height = i == 1 ? 100 : rows / 2;
        struct Screen *s = i ? OpenScreenTags(NULL, SA_Width, 320, SA_Height, height,
            SA_Depth, 8, SA_Quiet, TRUE, TAG_DONE) :
            OpenScreenTags(NULL, SA_Depth, 8, SA_Quiet, TRUE, TAG_DONE);
        if (!s) return FALSE;
        ULONG id = GetVPModeID(&s->ViewPort);
        bug("AUTO SCREEN: %lx %ld x %ld\n", id, (LONG)s->Width, (LONG)s->Height);
        ok &= id == (standard | LORES_KEY) && s->Width == 320 &&
              s->Height == (i ? height : rows);
        CloseScreen(s);
    }
    return ok;
}

int main(int argc, char **argv)
{
    BOOL aga = argc > 1 && strcmp(argv[1], "aga") == 0;
    BOOL user_list = aga || (argc > 1 && strcmp(argv[1], "user") == 0);
    BOOL shallow_ok = !aga || shallow_scan();
    BOOL modes_ok = !aga || automatic_modes();
    BOOL plain = screen_test(FALSE, user_list);
    BOOL lace = screen_test(TRUE, user_list);
    BOOL aga_ok = !aga || test_aga_screen();
    BOOL scroll_ok = test_scroll(aga);
    BOOL source_ok = !aga || test_source_mode();
    BOOL scan_ok = !aga || test_scan_double();

    bug("COPPER STORAGE TEST: progressive %ld, interlaced %ld\n", (LONG)plain, (LONG)lace);
    if (aga)
    {
        bug("COPPER STORAGE TEST: shallow scan and overlap %s, automatic modes %s\n",
            shallow_ok ? "PASS" : "FAIL", modes_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA palette and blank view %s\n", aga_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA source mode %s\n", source_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA scan doubling %s\n", scan_ok ? "PASS" : "FAIL");
    }
    bug("COPPER STORAGE TEST: %s scrolling %s\n", aga ? "AGA" : "16-bit", scroll_ok ? "PASS" : "FAIL");
    return shallow_ok && modes_ok && plain && lace && aga_ok && scroll_ok && source_ok && scan_ok ? RETURN_OK : RETURN_FAIL;
}
