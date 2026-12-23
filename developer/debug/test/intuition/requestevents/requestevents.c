/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("REQUEST EVENTS FAIL: %s\n", what);
        failures++;
    }
}

/* Inspect the application's port, including the code and address seen by
 * applications that wait for REQSET before drawing into the new layer. */
static void expect(struct Window *win, ULONG event, UWORD code, const char *what)
{
    struct IntuiMessage *msg;
    unsigned count = 0;
    BOOL valid = TRUE;

    while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort)))
    {
        count++;
        if (msg->Class != event || msg->Code != code ||
            msg->IDCMPWindow != win || msg->IAddress != win)
            valid = FALSE;
        ReplyMsg((struct Message *)msg);
    }
    check(valid && count == (event ? 1 : 0), what);
}

static void double_menu(struct Window *win, struct Requester *req, BOOL verify)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(*io)) : NULL;
    BOOL opened = io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0);
    int i;

    check(opened, "open input.device");
    if (opened)
    {
        struct InputEvent ie = {0};

        ModifyIDCMP(win, IDCMP_REQSET | (verify ? IDCMP_REQVERIFY : 0));
        check(SetDMRequest(win, req), "install double-menu requester");
        ie.ie_Class = IECLASS_RAWMOUSE;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &ie;
        io->io_Length = sizeof(ie);
        for (i = 0; i < 4; i++)
        {
            ie.ie_Code = IECODE_RBUTTON | ((i & 1) ? IECODE_UP_PREFIX : 0);
            ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | ((i & 1) ? 0 : IEQUALIFIER_RBUTTON);
            check(!DoIO((struct IORequest *)io), "send menu button");
            Delay(2);
        }
        if (verify)
        {
            struct IntuiMessage *msg = (struct IntuiMessage *)GetMsg(win->UserPort);

            check(msg && msg->Class == IDCMP_REQVERIFY && !win->FirstRequest,
                  "wait for application verification before opening");
            check(msg && msg->Code == 0, "REQVERIFY code is zero");
            if (msg)
                ReplyMsg((struct Message *)msg);
            for (i = 0; i < 20 && !win->FirstRequest; i++)
                Delay(1);
        }
        check(win->FirstRequest == req, "double menu opens the requester");
        expect(win, IDCMP_REQSET, IECODE_REQSET, "one double-menu REQSET");
        if (win->FirstRequest == req)
            EndRequest(req, win);
        ClearDMRequest(win);
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
}

int main(void)
{
    struct Window *win = OpenWindowTags(NULL, WA_Width, 240, WA_Height, 100,
        WA_Activate, TRUE, WA_IDCMP, IDCMP_REQSET | IDCMP_REQCLEAR, TAG_DONE);
    struct Requester req;
    BOOL opened;

    if (!win)
        return RETURN_FAIL;

    InitRequester(&req);
    req.Width = 100;
    req.Height = 40;
    opened = Request(&req, win);
    check(opened && req.ReqLayer && win->FirstRequest == &req, "requester ready");
    expect(win, IDCMP_REQSET, IECODE_REQSET, "one direct REQSET");
    if (opened)
        EndRequest(&req, win);
    expect(win, IDCMP_REQCLEAR, IECODE_REQCLEAR, "one REQCLEAR");

    req.Width = 0;
    opened = Request(&req, win);
    check(!opened, "empty requester rejected");
    if (opened)
        EndRequest(&req, win);
    expect(win, 0, 0, "no event on failure");

    req.Width = 100;
    ModifyIDCMP(win, IDCMP_REQCLEAR);
    opened = Request(&req, win);
    check(opened, "request without REQSET subscription");
    expect(win, 0, 0, "no unsubscribed REQSET");
    if (opened)
        EndRequest(&req, win);
    expect(win, IDCMP_REQCLEAR, IECODE_REQCLEAR, "REQCLEAR still subscribed");

    double_menu(win, &req, FALSE);
    Delay(50);
    double_menu(win, &req, TRUE);
    CloseWindow(win);
    bug("REQUEST EVENTS TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
