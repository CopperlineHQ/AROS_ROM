/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

#define USER_MOVES 610
#define COLOR_REGISTER 0x0182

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
static BOOL test_aga_blank(const struct CopList *list)
{
    struct View *saved = GfxBase->ActiView;
    WORD active = -1, blank;
    WORD i;

    if (!saved || !GfxBase->copinit || !list || !list->CopLStart ||
        list->Count > list->MaxCount)
        return FALSE;
    for (i = 0; i < list->Count; ++i)
        if (list->CopLStart[2 * i] == 0x01fc)
            active = list->CopLStart[2 * i + 1] & 3;

    LoadView(NULL);
    WaitTOF();
    WaitTOF();
    blank = GfxBase->copinit->fm0[0] == 0x01fc ? GfxBase->copinit->fm0[1] : -1;
    LoadView(saved);
    WaitTOF();
    WaitTOF();

    bug("COPPER STORAGE: AGA bitplane fetch %ld, blank FMODE %ld\n",
        (LONG)active, (LONG)blank);
    return active > 0 && blank == 0;
}

/* A wide, left-shifted six-plane selector like Emerald Mines. Check the
 * actual DMA window and the distance between successive bitmap rows. */
static BOOL test_aga_scroll(void)
{
    struct NewScreen ns = {0};
    struct Screen *screen;
    struct CopList *list;
    WORD i, modulo = -1, evenModulo = -1, fmode = -1;
    UWORD start = 0, stop = 0;
    BOOL ok;
    struct BitMap bitmap;
    UBYTE *planes;
    ULONG planeSize;

    InitBitMap(&bitmap, 6, 384, 240);
    planeSize = bitmap.BytesPerRow * bitmap.Rows;
    planes = AllocMem(bitmap.Depth * planeSize, MEMF_CHIP | MEMF_CLEAR);
    if (!planes)
        return FALSE;
    for (i = 0; i < bitmap.Depth; ++i)
        bitmap.Planes[i] = planes + i * planeSize;
    ns.CustomBitMap = &bitmap;
    ns.Type = CUSTOMSCREEN | CUSTOMBITMAP | SCREENQUIET;
    ns.LeftEdge = -9;
    ns.TopEdge = 21;
    ns.Width = 384;
    ns.Height = 240;
    ns.Depth = 6;
    ns.ViewModes = EXTRA_HALFBRITE;
    screen = OpenScreen(&ns);
    if (!screen)
    {
        FreeMem(planes, bitmap.Depth * planeSize);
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
                case 0x0092: start = move[1]; break;
                case 0x0094: stop = move[1]; break;
                case 0x0108: modulo = (WORD)move[1]; break;
                case 0x010a: evenModulo = (WORD)move[1]; break;
                case 0x01fc: fmode = move[1] & 3; break;
            }
        }
    bug("COPPER STORAGE: scrolled AGA fetch %lx..%lx, modulo %ld, FMODE %ld\n",
        (ULONG)start, (ULONG)stop, (LONG)modulo, (LONG)fmode);
    ok = ok && screen->LeftEdge == -9 && fmode == 3 && start >= 0x18 &&
         stop <= 0xd8 && stop >= start + 5 * 32 && modulo == evenModulo &&
         (stop - start + 32) / 4 + modulo == screen->RastPort.BitMap->BytesPerRow;
    CloseScreen(screen);
    FreeMem(planes, bitmap.Depth * planeSize);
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
        result &= test_aga_blank(list);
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

int main(int argc, char **argv)
{
    BOOL aga = argc > 1 && strcmp(argv[1], "aga") == 0;
    BOOL user_list = aga || (argc > 1 && strcmp(argv[1], "user") == 0);
    BOOL plain = screen_test(FALSE, user_list);
    BOOL lace = screen_test(TRUE, user_list);
    BOOL aga_ok = !aga || test_aga_screen();
    BOOL scroll_ok = !aga || test_aga_scroll();
    BOOL source_ok = !aga || test_source_mode();
    BOOL scan_ok = !aga || test_scan_double();

    bug("COPPER STORAGE TEST: progressive %ld, interlaced %ld\n", (LONG)plain, (LONG)lace);
    if (aga)
    {
        bug("COPPER STORAGE TEST: AGA palette and blank view %s\n", aga_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA source mode %s\n", source_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA scan doubling %s\n", scan_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA scrolling %s\n", scroll_ok ? "PASS" : "FAIL");
    }
    return plain && lace && aga_ok && scroll_ok && source_ok && scan_ok ? RETURN_OK : RETURN_FAIL;
}
