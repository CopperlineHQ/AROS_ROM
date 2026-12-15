/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Open the first menu using real input.device events. Run before opening
    a menu from the mouse or keyboard.
*/

#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("MENU WORKER FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL worker_exists(void)
{
    BOOL exists;

    Forbid();
    exists = FindTask("Intuition menu handler") != NULL;
    Permit();
    return exists;
}

static BOOL send_event(struct IOStdReq *io, struct InputEvent *event)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = event;
    io->io_Length = sizeof(*event);
    return DoIO((struct IORequest *)io) == 0;
}

static BOOL send_button(struct IOStdReq *io, UWORD code, UWORD qualifier)
{
    struct InputEvent event = {0};

    event.ie_Class = IECLASS_RAWMOUSE;
    event.ie_Code = code;
    event.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | qualifier;
    return send_event(io, &event);
}

static BOOL wait_pick(struct Window *window)
{
    int tick;

    for (tick = 0; tick < 30; tick++)
    {
        struct IntuiMessage *msg;
        BOOL got_pick = FALSE;

        while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)))
        {
            if (msg->Class == IDCMP_MENUPICK)
                got_pick = TRUE;
            ReplyMsg((struct Message *)msg);
        }

        if (got_pick)
            return TRUE;
        Delay(1);
    }
    return FALSE;
}

int main(void)
{
    struct IntuiText text = { .IText = "Item" };
    struct MenuItem item = {
        .Width = 72, .Height = 12, .Flags = ITEMTEXT | ITEMENABLED,
        .ItemFill = &text, .NextSelect = MENUNULL
    };
    struct Menu menu = {
        .LeftEdge = 12, .Width = 60, .Height = 11, .Flags = MENUENABLED,
        .MenuName = "Test", .FirstItem = &item
    };
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    struct Window *window = NULL;
    BOOL input_open = FALSE, menu_attached = FALSE, picked;
    struct IEPointerPixel pointer;
    struct InputEvent move = {0};

    if (port)
        io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (io)
        input_open = OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0;
    if (!check(input_open, "open input.device"))
        goto cleanup;

    window = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 22,
                            WA_Width, 240, WA_Height, 120,
                            WA_Activate, TRUE, WA_Title, (IPTR)"Menu worker test",
                            WA_IDCMP, IDCMP_MENUPICK, TAG_DONE);
    if (!check(window != NULL, "open the menu window"))
        goto cleanup;

    menu_attached = SetMenuStrip(window, &menu);
    if (!check(menu_attached, "attach the menu strip"))
        goto cleanup;
    check(!worker_exists(), "attaching the menu leaves its worker dormant");

    pointer.iepp_Screen = window->WScreen;
    pointer.iepp_Position.X = window->LeftEdge + 48;
    pointer.iepp_Position.Y = window->TopEdge + 30;
    move.ie_Class = IECLASS_NEWPOINTERPOS;
    move.ie_SubClass = IESUBCLASS_PIXEL;
    move.ie_EventAddress = &pointer;
    check(send_event(io, &move), "position the pointer in the window");
    Delay(3);
    check(send_button(io, IECODE_RBUTTON, IEQUALIFIER_RBUTTON), "open the menu");
    Delay(10);
    check(worker_exists(), "first menu interaction started the worker");
    check(send_button(io, IECODE_RBUTTON | IECODE_UP_PREFIX, 0), "release the menu");
    picked = wait_pick(window);
    if (!picked)
    {
        /* Sticky menus stay open after the right-button release. */
        send_button(io, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON);
        send_button(io, IECODE_LBUTTON | IECODE_UP_PREFIX, 0);
        picked = wait_pick(window);
    }
    check(picked, "the menu worker closed the menu and posted MENUPICK");

cleanup:
    if (menu_attached)
        ClearMenuStrip(window);
    if (window)
        CloseWindow(window);
    if (input_open)
        CloseDevice((struct IORequest *)io);
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("MENU WORKER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
