/*
 * Copyright (C) 2026, The AROS Development Team. All rights reserved.
 *
 * Run on a freshly booted CD32. Exercise the CDTV system preferences
 * through Exec, including the request used by the CDTVPrefs utility.
 */
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/errors.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#define DEVICE "bookmark.device"
#define PREFS 0x00010001UL
#define REQUEST(io) ((struct IORequest *)(io))

static ULONG checks, failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    checks++;
    if (!okay) {
        bug("BOOKMARK FAIL: %s\n", what);
        failures++;
    }
}

static BOOL installed(void)
{
    BOOL present;
    Forbid();
    present = FindName(&SysBase->DeviceList, DEVICE) != NULL;
    Permit();
    return present;
}

static LONG readPrefs(struct IOStdReq *io, ULONG offset, ULONG length, APTR data)
{
    io->io_Command = CMD_READ;
    io->io_Offset = offset;
    io->io_Length = length;
    io->io_Data = data;
    io->io_Actual = 0xdeadbeef;
    return DoIO(REQUEST(io));
}

static void exercise(struct IOStdReq *io)
{
    /* Bytes returned to CDTVPrefs on a CD32 with default PAL settings. */
    static const UBYTE prefs[] = {
        0x00, 0x81, 0x00, 0x2c, 0x00, 0x02, 0x7f, 0xff, 0x00, 0x07, 0x00, 0x00
    };
    UBYTE buf[sizeof(prefs) + 2];

    /* Some commands carry just an IORequest. Use io_Actual as a guard
     * immediately after the declared message. */
    io->io_Message.mn_Length = sizeof(struct IORequest);
    io->io_Command = CMD_INVALID;
    io->io_Actual = 0xdeadbeef;
    check(DoIO(REQUEST(io)) == IOERR_NOCMD && io->io_Actual == 0xdeadbeef,
          "unknown command preserves storage outside IORequest");
    check(readPrefs(io, 0, 1, buf) == IOERR_BADLENGTH && io->io_Actual == 0xdeadbeef,
          "reject truncated read request before touching IOStdReq fields");

    /* CDTVPrefs leaves the message length unset. */
    io->io_Message.mn_Length = 0;
    memset(buf, 0xa5, sizeof(buf));
    check(!readPrefs(io, 0, sizeof(prefs), buf + 1) &&
          io->io_Actual == sizeof(prefs) && !memcmp(buf + 1, prefs, sizeof(prefs)),
          "CDTVPrefs reads the default 12-byte record");
    io->io_Message.mn_Length = sizeof(*io);
    check(buf[0] == 0xa5 && buf[sizeof(buf) - 1] == 0xa5, "intact buffer guards");
    check(!GetMsg(io->io_Message.mn_ReplyPort), "no extra reply after DoIO");

    memset(buf, 0xa5, sizeof(buf));
    check(!readPrefs(io, 1, 3, buf + 1) && io->io_Actual == 3 &&
          !memcmp(buf + 1, prefs + 1, 3) && buf[0] == 0xa5 && buf[4] == 0xa5,
          "partial read respects byte offset and caller length");
    check(!readPrefs(io, 12, 0, buf) && !io->io_Actual && buf[0] == 0xa5,
          "empty read at end");
    check(readPrefs(io, 11, 2, buf) && !io->io_Actual && buf[0] == 0xa5,
          "reject read past the record");
    check(readPrefs(io, ~0UL, 2, buf) && !io->io_Actual,
          "reject wrapping offset");
    check(readPrefs(io, 1, ~0UL, buf) && !io->io_Actual,
          "reject wrapping length");
    check(readPrefs(io, 0, 1, NULL) == IOERR_BADADDRESS && !io->io_Actual,
          "reject missing destination");

    io->io_Command = CMD_WRITE;
    io->io_Data = buf;
    io->io_Length = sizeof(prefs);
    check(DoIO(REQUEST(io)) == IOERR_NOCMD, "no persistent writes");
    io->io_Command = CMD_READ;
    SendIO(REQUEST(io));
    check(!WaitIO(REQUEST(io)) && io->io_Actual == sizeof(prefs) &&
          !memcmp(buf, prefs, sizeof(prefs)) && !GetMsg(io->io_Message.mn_ReplyPort),
          "SendIO reads unchanged preferences and replies once");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq first = {0}, second = {0};
    ULONG before, during, after;

    if (!port)
        return RETURN_FAIL;
    first.io_Message.mn_ReplyPort = port;
    first.io_Message.mn_Length = sizeof(first);
    second = first;
    check(!installed(), "absent before first open");
    if (!OpenDevice(DEVICE, 0, REQUEST(&second), 0)) {
        check(FALSE, "unsupported unit opened");
        CloseDevice(REQUEST(&second));
    }
    check(!installed(), "failed open releases device");
    before = AvailMem(MEMF_CHIP);
    if (OpenDevice(DEVICE, PREFS, REQUEST(&first), 0)) {
        check(FALSE, "open CDTV system preferences");
        goto done;
    }
    during = AvailMem(MEMF_CHIP);
    check(installed(), "installed on demand");
    if (!OpenDevice(DEVICE, PREFS, REQUEST(&second), 0)) {
        CloseDevice(REQUEST(&first));
        check(installed(), "keep device for second opener");
        exercise(&second);
        CloseDevice(REQUEST(&second));
    } else {
        check(FALSE, "second open");
        CloseDevice(REQUEST(&first));
    }
    after = AvailMem(MEMF_CHIP);
    bug("BOOKMARK Chip free before %lu open %lu closed %lu\n", before, during, after);
    check(!installed(), "last close removes device");
    if (!OpenDevice(DEVICE, PREFS, REQUEST(&first), 0)) {
        CloseDevice(REQUEST(&first));
        check(!installed(), "reopened device released");
    } else
        check(FALSE, "reopen device");
done:
    DeleteMsgPort(port);
    bug("BOOKMARK TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
