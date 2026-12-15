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
        result &= test_aga_blank(list);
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

    bug("COPPER STORAGE TEST: progressive %ld, interlaced %ld\n", (LONG)plain, (LONG)lace);
    if (aga)
        bug("COPPER STORAGE TEST: AGA palette and blank view %s\n", aga_ok ? "PASS" : "FAIL");
    return plain && lace && aga_ok ? RETURN_OK : RETURN_FAIL;
}
