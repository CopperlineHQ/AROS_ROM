/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/lowlevel.h>
#include <proto/potgo.h>

struct Library *LowLevelBase;
static unsigned int checks, failures;

static void check(BOOL condition, CONST_STRPTR what)
{
    checks++;
    if (!condition)
    {
        failures++;
        bug("CREATEKEYS FAIL: %s\n", what);
    }
}

static ULONG control(ULONG tag, ULONG port)
{
    struct TagItem tags[] = { { tag, port }, { TAG_DONE, 0 } };
    return SystemControlA(tags);
}

static void collect(struct Window *window, UWORD port, const UWORD *expected, unsigned int count)
{
    struct IntuiMessage *msg;
    unsigned int got = 0, i;
    BOOL match = TRUE;

    for (i = 0; i < 300; i++)
    {
        while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)))
        {
            if (msg->Class == IDCMP_RAWKEY)
            {
                bug("CREATEKEYS event %04lx\n", (ULONG)msg->Code);
                if (got >= count || msg->Code != ((port << 8) | expected[got]))
                    match = FALSE;
                got++;
            }
            ReplyMsg((struct Message *)msg);
        }
        Delay(1);
    }
    check(match && got == count, count > 1 ? "ordered presses and releases, no duplicates" :
          "one final release and no more events after removal");
}

/* A VBlank poll must leave other potgo.resource users' pins reserved. */
static void check_potgo(void)
{
    struct Library *PotgoBase = OpenResource("potgo.resource");
    UWORD reserved, acquired;

    check(PotgoBase != NULL, "open potgo.resource");
    if (!PotgoBase)
        return;
    reserved = AllocPotBits(0x1000);
    check(reserved == 0x1000, "reserve one controller pin");
    if (reserved)
    {
        ReadJoyPort(1);
        acquired = AllocPotBits(reserved);
        check(!acquired, "sampling respects existing reservation");
        FreePotBits(reserved);
    }
}

#define EDGE(key) RAWKEY_PORT0_ ## key, RAWKEY_PORT0_ ## key | IECODE_UP_PREFIX

int main(int argc, char **argv)
{
    UWORD port = (argc > 1 && argv[1][0] == '0') ? 0 : 1;
    static const UWORD expected[] = {
        EDGE(BUTTON_RED), EDGE(BUTTON_BLUE), EDGE(JOY_RIGHT), EDGE(JOY_UP),
        EDGE(JOY_LEFT), EDGE(JOY_DOWN), EDGE(BUTTON_GREEN), EDGE(BUTTON_YELLOW),
        EDGE(BUTTON_PLAY), EDGE(BUTTON_REVERSE), EDGE(BUTTON_FORWARD),
        RAWKEY_PORT0_JOY_UP, RAWKEY_PORT0_BUTTON_RED,
        RAWKEY_PORT0_JOY_UP | IECODE_UP_PREFIX,
        RAWKEY_PORT0_BUTTON_RED | IECODE_UP_PREFIX,
        RAWKEY_PORT0_BUTTON_RED
    };
    static const UWORD released[] = { RAWKEY_PORT0_BUTTON_RED | IECODE_UP_PREFIX };
    struct TagItem both[] = {
        { SCON_AddCreateKeys, 0 }, { SCON_AddCreateKeys, 1 }, { TAG_DONE, 0 }
    };
    struct Screen *screen;
    struct Window *window = NULL;

    LowLevelBase = OpenLibrary("lowlevel.library", 40);
    if (!LowLevelBase)
        return RETURN_FAIL;
    check_potgo();
    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Depth, 2,
                           SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    if (screen)
        window = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
                                WA_Width, 240, WA_Height, 100,
                                WA_Activate, TRUE, WA_RMBTrap, TRUE,
                                WA_IDCMP, IDCMP_RAWKEY, TAG_DONE);
    check(window != NULL, "open raw key window");
    if (window)
    {
        check(control(SCON_AddCreateKeys, 4) == SCON_AddCreateKeys,
              "reject unsupported port");
        check(!SystemControlA(both), "enable both ports");
        check(!control(SCON_RemCreateKeys, port ^ 1), "remove the other port");
        check(!control(SCON_AddCreateKeys, port), "second registration");
        check(!control(SCON_RemCreateKeys, port), "retain original registration");
        bug("CREATEKEYS READY\n");
        collect(window, port, expected, sizeof(expected) / sizeof(expected[0]));
        check(!control(SCON_RemCreateKeys, port), "remove remaining port");
        bug("CREATEKEYS REMOVED\n");
        collect(window, port, released, 1);
        check(!control(SCON_AddCreateKeys, port), "enable again");
        check(!control(SCON_RemCreateKeys, port), "remove again");
        /* Leave two registrations active, as a game may do on exit. */
        check(!SystemControlA(both), "register for final close");
        CloseLibrary(LowLevelBase);
        LowLevelBase = OpenLibrary("lowlevel.library", 40);
        check(LowLevelBase != NULL, "reopen library");
        if (LowLevelBase)
        {
            check(control(SCON_RemCreateKeys, 0) == SCON_RemCreateKeys &&
                  control(SCON_RemCreateKeys, 1) == SCON_RemCreateKeys,
                  "last close drops registrations");
        }
        CloseWindow(window);
    }
    if (screen)
        CloseScreen(screen);
    if (LowLevelBase)
        CloseLibrary(LowLevelBase);
    bug("CREATEKEYS TEST: %lu checks, %lu failures\n", (ULONG)checks, (ULONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
