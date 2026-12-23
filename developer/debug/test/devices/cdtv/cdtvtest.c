/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on a freshly booted CD32 with a data track and an audio track 2
    lasting at least five seconds. Test the public device interfaces only.
*/
#include <aros/debug.h>
#include <devices/cd.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#define CDTV_PLAYTRACK 43
#define CDTV_STOP 53
#define CDTV_ATTENUATE 57
#define CDTV_PLAYLSN 44
#define CDTV_TOCLSN  48
#define REQUEST(io) ((struct IORequest *)(io))

static ULONG checks, failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    checks++;
    if (!okay) {
        bug("CDTV FAIL: %s\n", what);
        failures++;
    }
}

static BOOL installed(void)
{
    BOOL present;
    Forbid();
    present = FindName(&SysBase->DeviceList, "cdtv.device") != NULL;
    Permit();
    return present;
}

static LONG command(struct IOStdReq *io, UWORD cmd, ULONG offset,
                    ULONG length, APTR data)
{
    io->io_Command = cmd;
    io->io_Offset = offset;
    io->io_Length = length;
    io->io_Data = data;
    return DoIO(REQUEST(io));
}

static void exercise(struct IOStdReq *tv, struct IOStdReq *cd)
{
    union CDTOC native[3];
    ULONG toc[8] = {0};
    UBYTE data[12] = {0};
    struct CDInfo info;
    ULONG start;
    LONG result;

    if (command(cd, CD_TOCLSN, 0, 3, native) || cd->io_Actual != 3 ||
        (native[2].Entry.CtlAdr & 0x40)) {
        check(FALSE, "requires data track 1 and audio track 2");
        return;
    }
    /* Cross a sector boundary and read the ISO volume descriptor. */
    data[0] = data[11] = 0xa5;
    check(!command(tv, CMD_READ, 16 * 2048 - 2, 10, data + 1) &&
          tv->io_Actual == 10, "CDTV byte read across two sectors");
    check(data[4] == 'C' && data[5] == 'D' && data[6] == '0' &&
          data[7] == '0' && data[8] == '1', "ISO descriptor at sector 16");
    check(data[0] == 0xa5 && data[11] == 0xa5, "read stays in caller buffer");

    start = native[2].Entry.Position.LSN;
    toc[6] = 0xdeadbeef;
    check(!command(tv, CDTV_TOCLSN, 0, 3, toc) && tv->io_Actual == 2,
          "summary plus two tracks counts only tracks");
    check(toc[0] == (0x100UL | native[0].Summary.LastTrack) &&
          toc[1] == native[0].Summary.LeadOut.LSN, "disc summary and lead-out");
    check(toc[2] == 0x00140100 && toc[3] == 0 &&
          toc[4] == 0x00100200 && toc[5] == start, "data and audio entries");
    check(toc[6] == 0xdeadbeef, "TOC fits caller buffer");
    toc[2] = 0xdeadbeef;
    check(!command(tv, CDTV_TOCLSN, 0, 1, toc) && tv->io_Actual == 1 &&
          toc[2] == 0xdeadbeef, "summary alone counts as one entry");
    check(!command(tv, CDTV_TOCLSN, 2, 1, toc) && tv->io_Actual == 1 &&
          toc[0] == 0x00100200 && toc[1] == start && toc[2] == 0xdeadbeef,
          "nonzero track offset");
    check(!command(tv, CDTV_TOCLSN, native[0].Summary.LastTrack + 1, 2, toc) &&
          tv->io_Actual == 1 && !toc[0] && toc[1] == native[0].Summary.LeadOut.LSN &&
          toc[2] == 0xdeadbeef, "read lead-out as a single record");
    check(command(tv, CDTV_TOCLSN, 0, 0, toc) == CDERR_BADLENGTH,
          "reject empty TOC request");
    check(command(tv, CDTV_TOCLSN, 0, 1, NULL) == CDERR_BADADDRESS,
          "reject missing TOC buffer");
    check(command(tv, 0xffff, 0, 0, NULL) == CDERR_NOCMD, "unknown command");
    check(command(cd, CDTV_TOCLSN, 0, 1, toc) == CDERR_NOCMD,
          "native device does not accept CDTV TOC");
    check(!command(cd, CD_ATTENUATE, 0, 0, NULL) && !cd->io_Actual,
          "native command 44 mutes");
    check(!command(cd, CD_ATTENUATE, 0x7fff, 0, NULL) && cd->io_Actual == 0x7fff,
          "native command 44 unmutes");
    check(!command(cd, CD_PAUSE, 0, 0, NULL), "unpause drive");
    check(command(tv, CDTV_PLAYLSN, start, 0, NULL) == CDERR_BADLENGTH,
          "reject empty play interval");
    check(!command(tv, CDTV_ATTENUATE, 0x7fff, 0, NULL) &&
          tv->io_Actual == 0x7fff, "CDTV volume");
    check(command(cd, CD_PLAYTRACK, 2, 0, NULL) == CDERR_BADLENGTH,
          "native play still requires a count");
    struct IOStdReq stop = *tv;
    tv->io_Command = CDTV_PLAYTRACK;
    tv->io_Offset = 2;
    tv->io_Length = 0;
    SendIO(REQUEST(tv));
    Delay(8);
    check(!CheckIO(REQUEST(tv)) &&
          !command(cd, CD_INFO, 0, sizeof(info), &info) &&
          (info.Status & CDSTSF_PLAYING), "CDTV zero count plays one track");
    check(!command(&stop, CDTV_STOP, 0, 0, NULL) && !stop.io_Actual,
          "stop via second request");
    Delay(3);
    check(CheckIO(REQUEST(tv)) != NULL, "stop replies to play");
    if (!CheckIO(REQUEST(tv)))
        AbortIO(REQUEST(tv));
    check(WaitIO(REQUEST(tv)) == CDERR_ABORTED && tv->io_Command == CDTV_PLAYTRACK &&
          !tv->io_Length && !GetMsg(tv->io_Message.mn_ReplyPort),
          "single aborted reply preserves CDTV command and length");
    tv->io_Command = CDTV_PLAYLSN;
    tv->io_Offset = start;
    tv->io_Length = 300;
    tv->io_Data = NULL;
    SendIO(REQUEST(tv));
    Delay(8);
    check(!CheckIO(REQUEST(tv)) && !tv->io_Error, "CDTV command 44 stays pending");
    check(!command(cd, CD_INFO, 0, sizeof(info), &info) &&
          (info.Status & CDSTSF_PLAYING), "native device sees playback");
    if (!CheckIO(REQUEST(tv)))
        AbortIO(REQUEST(tv));
    result = WaitIO(REQUEST(tv));
    check(result == CDERR_ABORTED && tv->io_Command == CDTV_PLAYLSN,
          "abort completes original play request");
    check(!command(cd, CD_INFO, 0, sizeof(info), &info) &&
          !(info.Status & CDSTSF_PLAYING), "abort stops playback");
    tv->io_Length = 15;
    SendIO(REQUEST(tv));
    Delay(50);
    if (!CheckIO(REQUEST(tv)))
        AbortIO(REQUEST(tv));
    check(!WaitIO(REQUEST(tv)) && !GetMsg(tv->io_Message.mn_ReplyPort),
          "short play completes normally with a single reply");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq tv = {0}, other = {0}, cd = {0};
    ULONG before, during, after;

    if (!port)
        return RETURN_FAIL;
    tv.io_Message.mn_ReplyPort = port;
    tv.io_Message.mn_Length = sizeof(tv);
    cd = other = tv;
    check(!installed(), "device absent before first open");
    if (OpenDevice("cd.device", 0, REQUEST(&cd), 0)) {
        check(FALSE, "open native CD");
        goto done;
    }
    before = AvailMem(MEMF_CHIP);
    bug("CDTV baseline %lu\n", before);
    if (!OpenDevice("cdtv.device", 1, REQUEST(&other), 0)) {
        check(FALSE, "first open rejects invalid unit");
        CloseDevice(REQUEST(&other));
    }
    check(!installed(), "failed first open leaves no device");
    if (OpenDevice("cdtv.device", 0, REQUEST(&tv), 0)) {
        check(FALSE, "open CDTV unit 0");
        goto closecd;
    }
    during = AvailMem(MEMF_CHIP);
    check(installed() && tv.io_Device != cd.io_Device, "distinct device identities");
    if (!OpenDevice("cdtv.device", 1, REQUEST(&other), 0)) {
        check(FALSE, "reject nonexistent unit");
        CloseDevice(REQUEST(&other));
    }
    if (!OpenDevice("cdtv.device", 0, REQUEST(&other), 0)) {
        CloseDevice(REQUEST(&other));
        check(installed(), "keep device while still open");
    } else
        check(FALSE, "second open");
    exercise(&tv, &cd);
    CloseDevice(REQUEST(&tv));
    after = AvailMem(MEMF_CHIP);
    bug("CDTV Chip free before %lu open %lu closed %lu\n", before, during, after);
    check(!installed(), "last close releases device");
    if (!OpenDevice("cdtv.device", 0, REQUEST(&tv), 0)) {
        CloseDevice(REQUEST(&tv));
        check(!installed(), "release after reopening");
    } else
        check(FALSE, "reopen device");
closecd:
    CloseDevice(REQUEST(&cd));
done:
    DeleteMsgPort(port);
    bug("CDTV TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
