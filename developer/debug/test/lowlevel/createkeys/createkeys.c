/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <aros/asmcall.h>
#include <devices/input.h>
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
static volatile ULONG keyboardCalls, keyCode;

static AROS_UFH2(void, keyboard,
    AROS_UFHA(ULONG, key, D0), AROS_UFHA(APTR, data, A1))
{
    AROS_USERFUNC_INIT
    keyCode = key;
    keyboardCalls++;
    AROS_USERFUNC_EXIT
}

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

static void check_keyboard(void)
{
    struct MsgPort *mp = CreateMsgPort();
    struct IOStdReq *io = mp ? (struct IOStdReq *)CreateIORequest(mp, sizeof(*io)) : NULL;
    if (io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0))
    {
        struct InputEvent event = {0};
        unsigned i;
        for (i = 0; i < 2; ++i)
        {
            event.ie_Class = IECLASS_RAWKEY;
            event.ie_Code = 0x20 | (i ? IECODE_UP_PREFIX : 0);
            io->io_Command = IND_WRITEEVENT;
            io->io_Data = &event;
            io->io_Length = sizeof(event);
            DoIO((struct IORequest *)io);
            Delay(2);
            check(keyboardCalls == i + 1 && keyCode == (i ? 0xff : 0x20) &&
                  GetKey() == keyCode, "keyboard press and release still reach both APIs");
        }
        CloseDevice((struct IORequest *)io);
    }
    else
        check(FALSE, "open input.device");
    if (io) DeleteIORequest((struct IORequest *)io);
    if (mp) DeleteMsgPort(mp);
}

static void collect(struct Window *window, UWORD port, const UWORD *expected, unsigned int count)
{
    struct IntuiMessage *msg;
    unsigned int got = 0, i;
    BOOL match = TRUE, unchanged = TRUE;
    ULONG initial = GetKey(), repeats = 0, pressed = 0, last = 0;
    BOOL cadence = TRUE;

    for (i = 0; i < 300; i++)
    {
        while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)))
        {
            if (msg->Class == IDCMP_RAWKEY)
            {
                ULONG now = msg->Seconds * 1000000UL + msg->Micros;
                if (msg->Qualifier & IEQUALIFIER_REPEAT)
                {
                    /* A repeat queued before removal may precede the up
                     * event, but none may follow it. */
                    if ((count == 1 ? got != 0 : got != count) ||
                        msg->Code != ((port << 8) | RAWKEY_PORT0_BUTTON_RED))
                        match = FALSE;
                    if (!repeats)
                        cadence = now - pressed >= 540000 && now - pressed <= 620000;
                    else if (now - last < 14000 || now - last > 26000)
                        cadence = FALSE;
                    last = now;
                    repeats++;
                }
                else
                {
                    if (got >= count || msg->Code != ((port << 8) | expected[got]))
                        match = FALSE;
                    pressed = now;
                    got++;
                }
                if (GetKey() != initial)
                    unchanged = FALSE;
            }
            ReplyMsg((struct Message *)msg);
        }
        Delay(1);
    }
    check(unchanged, "controller events leave GetKey unchanged");
    if (count > 1)
    {
        bug("CREATEKEYS repeats %lu\n", repeats);
        check(repeats >= 5 && cadence, "held Red repeats after 29 PAL frames, then every frame");
    }
    check(match && got == count, count > 1 ? "ordered press and release edges" :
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
        APTR handler = AddKBInt((APTR)keyboard, NULL);
        check(handler != NULL, "register keyboard interrupt");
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
        /* Without a raw-key window Intuition passes the event on to
         * lowlevel's own handler. Hold Red once more in this interval. */
        ModifyIDCMP(window, 0);
        check(!control(SCON_AddCreateKeys, port), "enable without a raw-key window");
        {
            ULONG initial = GetKey();
            BOOL unchanged = TRUE, sawRed = FALSE;
            unsigned i;
            bug("CREATEKEYS KEYBOARD CHECK\n");
            for (i = 0; i < 200; ++i)
            {
                if (GetKey() != initial) unchanged = FALSE;
                if (ReadJoyPort(port) & JPF_BUTTON_RED) sawRed = TRUE;
                Delay(1);
            }
            check(sawRed, "pad pressed during keyboard check");
            check(unchanged, "pad leaves GetKey unchanged without IDCMP");
        }
        check(!control(SCON_RemCreateKeys, port), "remove without a raw-key window");
        check(!keyboardCalls, "pad events do not invoke keyboard interrupts");
        check_keyboard();
        if (handler)
            RemKBInt(handler);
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
