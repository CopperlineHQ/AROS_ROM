/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Measure the cost of an unused CON: handle and exercise history through
    the real console and input devices. Run with a graphical console and
    leave the keyboard alone while the test window is active.
*/

#define DEBUG 1
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#include <string.h>

static int failures;

static BOOL check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("FAIL: %s\n", what);
        failures++;
    }
    return ok;
}

static BOOL send_key(struct IOStdReq *io, UWORD code, UWORD qualifier)
{
    struct InputEvent event = { 0 };

    event.ie_Class = IECLASS_RAWKEY;
    event.ie_Code = code;
    event.ie_Qualifier = qualifier;
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    return DoIO((struct IORequest *)io) == 0;
}

static BOOL submit(struct IOStdReq *io, BPTR con, const char *expected)
{
    char line[8];
    LONG length;

    if (!check(send_key(io, RAWKEY_RETURN, 0), "inject Return") ||
        !check(WaitForChar(con, 1000000), "console input arrived"))
        return FALSE;

    length = Read(con, line, sizeof(line));
    if (length != (LONG)strlen(expected) || memcmp(line, expected, length))
    {
        bug("FAIL: expected '%s', read %ld bytes\n", expected, (long)length);
        failures++;
        return FALSE;
    }
    return TRUE;
}

int main(void)
{
    static const char console[] = "CON:0/16/300/160/Console history test/AUTO";
    static const UWORD digit_keys[] = {
        RAWKEY_0, RAWKEY_1, RAWKEY_2, RAWKEY_3, RAWKEY_4,
        RAWKEY_5, RAWKEY_6, RAWKEY_7, RAWKEY_8, RAWKEY_9
    };
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    BPTR con = BNULL;
    ULONG before, after;
    int i;

    if (port)
        io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (!check(io && OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0,
               "open input.device"))
        goto cleanup;

    /* Warm the handler and libraries before measuring the next handle. */
    con = Open(console, MODE_OLDFILE);
    if (!check(con != BNULL, "warm console handler"))
        goto close_input;
    Close(con);

    before = AvailMem(MEMF_ANY);
    con = Open(console, MODE_OLDFILE);
    if (!check(con != BNULL, "open unused console"))
        goto close_input;
    after = AvailMem(MEMF_ANY);
    bug("CONSOLE HISTORY unused handle: %ld bytes\n", (long)(before - after));
    /* The unused handle and its DOS handler can include an 8 KiB stack. */
    check(before >= after && before - after < 12 * 1024,
          "unused console does not reserve full history storage");

    if (!check(Write(con, "\n", 1) == 1, "open console window"))
        goto close_input;
    WaitForChar(con, 0);
    Delay(5);

    for (i = 0; i < 35; i++)
    {
        char expected[] = { '0' + i / 10, '0' + i % 10, '\n', '\0' };

        if (!check(send_key(io, digit_keys[i / 10], 0) &&
                   send_key(io, digit_keys[i % 10], 0), "inject digits") ||
            !submit(io, con, expected))
            goto close_input;
    }

    if (!check(send_key(io, RAWKEY_UP, 0), "recall recent line") ||
        !submit(io, con, "34\n"))
        goto close_input;

    if (!check(send_key(io, RAWKEY_UP, IEQUALIFIER_LSHIFT), "recall oldest line"))
        goto close_input;
    submit(io, con, "03\n");

close_input:
    if (con)
        Close(con);
    CloseDevice((struct IORequest *)io);
cleanup:
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("CONSOLE HISTORY %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
