/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run only in a disposable emulator with the REMOVE argument. This test
 * removes the input task and needs a reboot afterwards. Watch serial. */
#include <aros/debug.h>
#include <devices/input.h>
#include <exec/errors.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

static ULONG failures;
static void check(BOOL ok, CONST_STRPTR what)
{
    if (!ok) {
        bug("INPUT GONE FAIL: %s\n", what);
        failures++;
    }
}

static void idle(void)
{
    Wait(0);
}

int main(int argc, char **argv)
{
    struct Task *worker, *other;
    struct MsgPort *port;
    struct IOStdReq req = {0};
    struct IORequest *io = (struct IORequest *)&req;
    struct Screen *screen;
    struct Window *win;

    if (argc != 2 || strcmp(argv[1], "REMOVE")) {
        bug("INPUT GONE: skipped (REMOVE requires disposable emulator)\n");
        return RETURN_WARN;
    }
    port = CreateMsgPort();
    if (!port)
        return RETURN_FAIL;
    req.io_Message.mn_ReplyPort = port;
    req.io_Message.mn_Length = sizeof(req);
    if (OpenDevice("input.device", 0, io, 0)) {
        DeleteMsgPort(port);
        return RETURN_FAIL;
    }
    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Depth, 1, TAG_DONE);
    win = screen ? OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Width, 120, WA_Height, 48, WA_IDCMP, IDCMP_RAWKEY, TAG_DONE) : NULL;
    worker = FindTask("input.device");
    if (!worker || !win) {
        check(FALSE, "prepare window and input task");
        goto done;
    }

    other = NewCreateTask(TASKTAG_NAME, "input.device", TASKTAG_PC, idle, TAG_DONE);
    if (other)
        RemTask(other);
    req.io_Command = CMD_START;
    check(other && !DoIO(io), "removing a namesake leaves input running");

    /* Keep a request on the command port until removal. */
    Forbid();
    SendIO(io);
    RemTask(worker);
    Permit();
    if (!CheckIO(io)) {
        bug("INPUT GONE FAIL: stranded request, reboot now\n");
        Wait(0);
    }
    check(WaitIO(io) == IOERR_ABORTED && !GetMsg(port), "abort queued request once");
    check(DoIO(io) == IOERR_ABORTED && (io->io_Flags & IOF_QUICK),
          "fail fast without a worker");
    SendIO(io);
    check(WaitIO(io) == IOERR_ABORTED && !GetMsg(port), "reply to asynchronous caller");

    WORD left = win->LeftEdge;
    MoveWindow(win, 8, 0);
    check(win->LeftEdge == left + 8, "move window without input task");
    CloseWindow(win);
    win = NULL;
    check(!screen->FirstWindow, "close window without input task");
    win = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Width, 120, WA_Height, 48, TAG_DONE);
    check(win != NULL && screen->FirstWindow == win, "reopen window");

done:
    if (win) CloseWindow(win);
    if (screen) check(CloseScreen(screen), "close screen");
    /* The console can be opened lazily after input has gone away. */
    check(PutStr("Console output after input removal\n") == 0, "console output");
    CloseDevice(io);
    DeleteMsgPort(port);
    bug("INPUT GONE TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
