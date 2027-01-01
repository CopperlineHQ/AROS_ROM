/* Copyright (C) 2027, The AROS Development Team. All rights reserved. */

/* Run first on a small Amiga with a silent Startup-Sequence. */
#include <aros/debug.h>
#include <devices/conunit.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <exec/errors.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

static ULONG failures;
static struct MsgPort *replies;
static struct IOStdReq input, library, reader, second;

static void check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("CONSOLE LIFE FAIL: %s\n", what);
        failures++;
    }
}

static BOOL open_device(struct IOStdReq *io, const char *name, ULONG unit,
                        struct Window *win)
{
    memset(io, 0, sizeof(*io));
    io->io_Message.mn_Length = sizeof(*io);
    io->io_Message.mn_ReplyPort = replies;
    io->io_Data = win;
    io->io_Length = win ? sizeof(*win) : 0;
    return !OpenDevice(name, unit, (struct IORequest *)io, 0);
}

static void key(UWORD code)
{
    struct InputEvent e = {0};
    e.ie_Class = IECLASS_RAWKEY;
    e.ie_Code = code;
    input.io_Command = IND_WRITEEVENT;
    input.io_Data = &e;
    input.io_Length = sizeof(e);
    check(!DoIO((struct IORequest *)&input), "send key");
}

static void read_key(void)
{
    UBYTE buf[8];
    struct IORequest *io = (struct IORequest *)&reader;
    reader.io_Command = CMD_READ;
    reader.io_Data = buf;
    reader.io_Length = sizeof(buf);
    SendIO(io);
    key(RAWKEY_A);
    key(RAWKEY_A | IECODE_UP_PREFIX);
    for (int i = 0; i < 10 && !CheckIO(io); ++i)
        Delay(1);
    if (!CheckIO(io))
        AbortIO(io);
    check(!WaitIO(io) && reader.io_Actual == 1 && buf[0] == 'a', "read one key");

    /* A repeated handler registration would leave another character. */
    SendIO(io);
    Delay(1);
    if (!CheckIO(io))
        AbortIO(io);
    check(WaitIO(io) == IOERR_ABORTED, "cancel pending read");
}

static void exercise(struct Window *win)
{
    ULONG before = 0, after;
    check(!FindTask("console.device"), "library open needs no worker");
    for (int i = 0; i < 8; ++i)
    {
        if (!open_device(&reader, "console.device", CONU_STANDARD, win))
        {
            check(FALSE, "open unit");
            return;
        }
        check(FindTask("console.device") != NULL, "start worker");
        if (open_device(&second, "console.device", CONU_STANDARD, win))
            CloseDevice((struct IORequest *)&second);
        else
            check(FALSE, "second unit");
        read_key();
        /* Race a queued key and a pending shutdown against immediate
         * reuse of the same window and request. */
        if (!(i & 1))
        {
            BYTE pri = SetTaskPri(FindTask(NULL), 15);
            key(RAWKEY_B);
            key(RAWKEY_B | IECODE_UP_PREFIX);
            CloseDevice((struct IORequest *)&reader);
            BOOL reopened = open_device(&reader, "console.device", CONU_STANDARD, win);
            SetTaskPri(FindTask(NULL), pri);
            if (!reopened)
            {
                check(FALSE, "immediate reopen");
                return;
            }
            read_key();
        }
        CloseDevice((struct IORequest *)&reader);
        if (i & 1)
        {
            Delay(3);
            check(!FindTask("console.device"), "last close releases worker");
        }
        if (i == 1)
            before = AvailMem(MEMF_PUBLIC);
    }
    after = AvailMem(MEMF_PUBLIC);
    bug("CONSOLE LIFE: repeated opens cost %ld bytes\n", (LONG)(before - after));
    check(after + 256 >= before, "no retained worker storage");
}

int main(void)
{
    struct Screen *screen;
    struct Window *win;
    replies = CreateMsgPort();
    if (!replies)
        return RETURN_FAIL;
    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Depth, 1, TAG_DONE);
    win = screen ? OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Width, 240, WA_Height, 80, WA_Activate, TRUE, TAG_DONE) : NULL;
    if (win && open_device(&input, "input.device", 0, NULL))
    {
        if (open_device(&library, "console.device", CONU_LIBRARY, NULL))
        {
            exercise(win);
            CloseDevice((struct IORequest *)&library);
        }
        else
            check(FALSE, "library open");
        CloseDevice((struct IORequest *)&input);
    }
    else
        check(FALSE, "window and input");
    if (win)
        CloseWindow(win);
    if (screen)
        CloseScreen(screen);
    DeleteMsgPort(replies);
    bug("CONSOLE LIFE TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
