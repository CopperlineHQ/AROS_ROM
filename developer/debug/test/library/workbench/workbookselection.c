/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Boot from TEST with no disk.info, ENV: or ENVARC: before LoadWB.
    RAM Disk and TEST use the two default floppy images on the backdrop.
    Run again with OFFLINE to exercise the missing volume requester.
*/
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <string.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("WORKBOOK FAIL: %s\n", what);
        ++failures;
    }
}

static void send(struct IOStdReq *io, struct InputEvent *event)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = event;
    io->io_Length = sizeof(*event);
    check(!DoIO((struct IORequest *)io), "send input");
}

static void click(struct IOStdReq *io, struct Screen *screen, WORD x, BOOL shift)
{
    struct IEPointerPixel pos = {0};
    struct InputEvent move = {0}, button = {0}, key = {0};

    pos.iepp_Screen = screen;
    pos.iepp_Position.X = x;
    pos.iepp_Position.Y = 37;
    move.ie_Class = IECLASS_NEWPOINTERPOS;
    move.ie_SubClass = IESUBCLASS_PIXEL;
    move.ie_EventAddress = &pos;
    send(io, &move);
    if (shift) {
        key.ie_Class = IECLASS_RAWKEY;
        key.ie_Code = RAWKEY_LSHIFT;
        key.ie_Qualifier = IEQUALIFIER_LSHIFT;
        send(io, &key);
    }
    button.ie_Class = IECLASS_RAWMOUSE;
    button.ie_Code = IECODE_LBUTTON;
    button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON;
    send(io, &button);
    button.ie_Code |= IECODE_UP_PREFIX;
    button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    send(io, &button);
    if (shift) {
        key.ie_Code |= IECODE_UP_PREFIX;
        key.ie_Qualifier = 0;
        send(io, &key);
    }
    Delay(6);
}

static unsigned int drawer_count(struct Screen *screen)
{
    struct Window *win;
    ULONG lock = LockIBase(0);
    unsigned int drawers = 0;

    for (win = screen->FirstWindow; win; win = win->NextWindow)
        if ((win->Flags & WFLG_WBENCHWINDOW) && !(win->Flags & WFLG_BACKDROP))
            ++drawers;
    UnlockIBase(lock);
    return drawers;
}

/* Cover the disk icons and a blank area. The desktop should repaint
 * both without holding a window-sized copy of the obscured pixels. */
static void check_backdrop(struct Screen *screen)
{
    struct RastPort *rp = &screen->RastPort;
    UBYTE pixels[8][32];
    ULONG before;
    struct Window *cover;
    BOOL restored = TRUE;

    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 0; x < 32; ++x)
            pixels[y][x] = ReadPixel(rp, x * 4 + 1, 18 + y * 6);

    before = AvailMem(MEMF_CHIP);
    cover = OpenWindowTags(NULL, WA_PubScreen, screen,
        WA_Left, 0, WA_Top, 14, WA_Width, 480, WA_Height, 120,
        WA_Borderless, TRUE, WA_SimpleRefresh, TRUE, TAG_DONE);
    if (!cover) {
        check(FALSE, "open cover window");
        return;
    }
    SetRast(cover->RPort, 3);
    check((LONG)(before - AvailMem(MEMF_CHIP)) < 8192, "desktop backing memory");
    CloseWindow(cover);
    Delay(25);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 0; x < 32; ++x)
            restored &= ReadPixel(rp, x * 4 + 1, 18 + y * 6) == pixels[y][x];
    check(restored, "desktop pixels after uncovering");
}

static void exercise(struct IOStdReq *io, struct Screen *screen)
{
    struct RastPort *rp = &screen->RastPort;
    LONG ram = ReadPixel(rp, 32, 37), test = ReadPixel(rp, 80, 37);
    LONG selected;

    check_backdrop(screen);
    click(io, screen, 32, FALSE);
    selected = ReadPixel(rp, 32, 37);
    check(selected != ram, "first click selects RAM Disk");
    Delay(45);
    click(io, screen, 32, FALSE);
    check(ReadPixel(rp, 32, 37) == selected, "second click keeps selection");
    click(io, screen, 80, FALSE);
    check(ReadPixel(rp, 32, 37) == ram && ReadPixel(rp, 80, 37) != test,
          "another icon takes the selection");
    click(io, screen, 32, TRUE);
    check(ReadPixel(rp, 32, 37) == selected && ReadPixel(rp, 80, 37) != test,
          "shift-click extends selection");
    click(io, screen, 180, FALSE);
    check(ReadPixel(rp, 32, 37) == ram && ReadPixel(rp, 80, 37) == test,
          "empty space clears selection");
    /* A click on a different icon interrupts the double-click even
     * when Shift keeps the original selection. */
    click(io, screen, 32, TRUE);
    click(io, screen, 80, TRUE);
    click(io, screen, 32, TRUE);
    check(ReadPixel(rp, 32, 37) == ram && ReadPixel(rp, 80, 37) != test &&
          drawer_count(screen) == 0, "Shift-clicks on different icons are independent");
    click(io, screen, 180, FALSE);
    click(io, screen, 32, FALSE);
    click(io, screen, 32, FALSE);
    Delay(30);
    check(ReadPixel(rp, 32, 37) == selected, "double-click keeps selection");
    check(drawer_count(screen) == 1, "double-click opens a drawer");

    Delay(45);
    click(io, screen, 80, TRUE);
    click(io, screen, 80, TRUE);
    Delay(45);
    check(ReadPixel(rp, 32, 37) == selected && ReadPixel(rp, 80, 37) != test,
          "shift-double-click keeps both icons selected");
    check(drawer_count(screen) == 2, "shift-double-click opens a second drawer");
    click(io, screen, 80, TRUE);
    check(ReadPixel(rp, 32, 37) == selected && ReadPixel(rp, 80, 37) == test,
          "single shift-click still toggles one icon off");
}

/* Publish a test volume without a handler, as for an ejected disk.
 * Restore it using RAM's handler so DOS can complete the retry. */
static void offline(struct IOStdReq *io, struct Screen *screen,
                    struct DosList *volume, struct MsgPort *ram)
{
    struct InputEvent inserted = {0};
    unsigned int tick;
    BOOL requested = FALSE;

    click(io, screen, 32, FALSE);
    click(io, screen, 32, FALSE);
    for (tick = 0; tick < 60 && !requested; ++tick) {
        ULONG lock = LockIBase(0);
        struct Window *win = screen->FirstWindow;
        requested = win && !(win->Flags & WFLG_WBENCHWINDOW) &&
                    (win->IDCMPFlags & IDCMP_DISKINSERTED);
        UnlockIBase(lock);
        Delay(1);
    }
    check(requested, "offline icon opens a disk requester");
    volume->dol_Task = ram;
    inserted.ie_Class = IECLASS_DISKINSERTED;
    send(io, &inserted);
    Delay(45);
    check(drawer_count(screen) == 1, "restoring the volume opens its drawer");
}

int main(int argc, char **argv)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(*io)) : NULL;
    struct Screen *screen;
    struct DosList *volume = NULL;
    struct MsgPort *handler = DeviceProc("RAM:");

    if (io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0)) {
        if (argc > 1 && !strcmp(argv[1], "OFFLINE")) {
            volume = MakeDosEntry("Offline", DLT_VOLUME);
            if (!volume || !handler || !AddDosEntry(volume)) {
                if (volume) FreeDosEntry(volume);
                check(FALSE, "create offline test volume");
                volume = NULL;
            }
        }
        check(StartWorkbench(0, NULL), "start Workbook");
        Delay(100);
        screen = LockPubScreen(NULL);
        if (screen) {
            if (volume)
                offline(io, screen, volume, handler);
            else
                exercise(io, screen);
            UnlockPubScreen(NULL, screen);
        } else
            check(FALSE, "lock Workbench screen");
        Forbid();
        BOOL separate = FindTask("Workbench Handler") != NULL;
        Permit();
        check(!separate, "browsing drawers needs only the desktop task");
        if (volume && RemDosEntry(volume))
            FreeDosEntry(volume);
        CloseDevice((struct IORequest *)io);
    } else
        check(FALSE, "open input.device");
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("WORKBOOK TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
