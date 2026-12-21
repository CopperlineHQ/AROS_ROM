/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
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

static BOOL screen_test(BOOL lace, BOOL user_list)
{
    struct Screen *screen = OpenScreenTags(NULL,
        SA_DisplayID, PAL_MONITOR_ID | (lace ? LORESLACE_KEY : LORES_KEY),
        SA_Width, 320, SA_Height, lace ? 512 : 256, SA_Depth, 2,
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

/* A wide, left-shifted six-plane selector like Emerald Mines. Check the
 * actual DMA window and the distance between successive bitmap rows. */
static BOOL check_scroll(WORD left, LONG expectedOffset)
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
    ns.LeftEdge = left;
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
                case 0x00e0: address |= (ULONG)move[1] << 16; break;
                case 0x00e2: address |= move[1]; break;
                case 0x0092: start = move[1]; break;
                case 0x0094: stop = move[1]; break;
                case 0x0108: modulo = (WORD)move[1]; break;
                case 0x010a: evenModulo = (WORD)move[1]; break;
                case 0x01fc: fmode = move[1] & 3; break;
            }
        }
    bug("COPPER STORAGE: scrolled AGA fetch %lx..%lx, modulo %ld, FMODE %ld\n",
        (ULONG)start, (ULONG)stop, (LONG)modulo, (LONG)fmode);
    bug("COPPER STORAGE: left %ld, plane offset %ld\n", (LONG)left, (LONG)(address - (IPTR)planes));
    ok = ok && screen->LeftEdge == left && address == (IPTR)planes + expectedOffset && fmode == 3 && start >= 0x18 &&
         stop <= 0xd8 && stop >= start + 5 * 32 && modulo == evenModulo &&
         (stop - start + 32) / 4 + modulo == screen->RastPort.BitMap->BytesPerRow;
    CloseScreen(screen);
    FreeMem(planes, bitmap.Depth * planeSize);
    return ok;
}

static BOOL test_aga_scroll(void)
{
    BOOL ok = check_scroll(-9, 0);
    ok &= check_scroll(4, 0);
    ok &= check_scroll(-57, 8);
    return ok;
}

static BOOL test_aga_screen(void)
{
    struct Screen *screen;
    BOOL result = FALSE;

    SetChipRev(SETCHIPREV_AA);
    screen = OpenScreenTags(NULL,
        SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, SA_Width, 320, SA_Height, 256,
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

int main(int argc, char **argv)
{
    BOOL aga = argc > 1 && strcmp(argv[1], "aga") == 0;
    BOOL user_list = aga || (argc > 1 && strcmp(argv[1], "user") == 0);
    BOOL plain = screen_test(FALSE, user_list);
    BOOL lace = screen_test(TRUE, user_list);
    BOOL aga_ok = !aga || test_aga_screen();
    BOOL scroll_ok = !aga || test_aga_scroll();

    bug("COPPER STORAGE TEST: progressive %ld, interlaced %ld\n", (LONG)plain, (LONG)lace);
    if (aga)
    {
        bug("COPPER STORAGE TEST: AGA palette and blank view %s\n", aga_ok ? "PASS" : "FAIL");
        bug("COPPER STORAGE TEST: AGA scrolling %s\n", scroll_ok ? "PASS" : "FAIL");
    }
    return plain && lace && aga_ok && scroll_ok ? RETURN_OK : RETURN_FAIL;
}
