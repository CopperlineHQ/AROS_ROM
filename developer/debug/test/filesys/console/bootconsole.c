/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run from Startup-Sequence. The default case expects Ctrl-C after the
    prompt. The "wait" case expects a character after the first timeout.
    The "close" case needs no input: it opens, duplicates and closes
    streams while a wait is outstanding.
    "reset" checks cursor position after ESC c, including split writes.
*/

#include <aros/debug.h>
#include <devices/conunit.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static BOOL test_reset(void)
{
    struct InfoData info = {0};
    struct IOStdReq *request;
    struct ConUnit *unit;
    BPTR output = Output();

    if (Write(output, "old\ntext", 8) != 8 ||
        !DoPkt(GetConsoleTask(), ACTION_DISK_INFO, MKBADDR(&info), 0, 0, 0, 0))
        return FALSE;
    request = (struct IOStdReq *)info.id_InUse;
    if (!request || !request->io_Unit)
        return FALSE;
    unit = (struct ConUnit *)request->io_Unit;
    if (Write(output, "\033cOK", 4) != 4 || unit->cu_XCP != 2 || unit->cu_YCP != 0)
        return FALSE;
    return Write(output, "\033", 1) == 1 && Write(output, "c!", 2) == 2 &&
        unit->cu_XCP == 1 && unit->cu_YCP == 0;
}

static BOOL test_break(void)
{
    static const char message[] = "Waiting for Ctrl-C without a console read\n";
    unsigned int attempt;

    Write(Output(), message, sizeof(message) - 1);
    SetSignal(0, SIGBREAKF_CTRL_C);
    *(volatile UWORD *)0xdff1be = 0xbcb;
    for (attempt = 0; attempt < 50; ++attempt)
    {
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            return TRUE;
        Delay(5);
    }
    return FALSE;
}

static BOOL test_wait(void)
{
    static const char message[] = "Waiting for a console character with fragmented memory\n";
    APTR blocks[12];
    ULONG sizes[12], count = 0;
    BOOL fragmented, timed_out, received;

    Write(Output(), message, sizeof(message) - 1);
    while (count < sizeof(blocks) / sizeof(*blocks))
    {
        ULONG largest = AvailMem(MEMF_PUBLIC | MEMF_LARGEST);
        if (largest < 8192)
            break;
        sizes[count] = largest - 4096;
        blocks[count] = AllocMem(sizes[count], MEMF_PUBLIC);
        if (!blocks[count])
            break;
        ++count;
    }
    fragmented = AvailMem(MEMF_PUBLIC | MEMF_LARGEST) < 8192;
    *(volatile UWORD *)0xdff1be = 0xbce;
    timed_out = !WaitForChar(Input(), 100000) && IoErr() == 0;
    received = WaitForChar(Input(), 2000000);
    while (count > 0)
    {
        --count;
        FreeMem(blocks[count], sizes[count]);
    }
    bug("BOOT CONSOLE WAIT: fragmented %ld, timeout %ld, received %ld\n",
        (LONG)fragmented, (LONG)timed_out, (LONG)received);
    return fragmented && timed_out && received;
}

/* Leave less than 8 KiB contiguous, as test_wait() does, so the input task
 * serves the wait. */
static ULONG fragment(APTR *blocks, ULONG *sizes, ULONG room)
{
    ULONG count = 0;

    while (count < room)
    {
        ULONG largest = AvailMem(MEMF_PUBLIC | MEMF_LARGEST);
        if (largest < 8192)
            break;
        sizes[count] = largest - 4096;
        blocks[count] = AllocMem(sizes[count], MEMF_PUBLIC);
        if (!blocks[count])
            break;
        ++count;
    }
    return count;
}

static BOOL test_close(void)
{
    static const char message[] = "Closing streams during a console wait\n";
    BPTR input = Input();
    struct FileHandle *stream = BADDR(input);
    struct MsgPort *reply = CreateMsgPort();
    struct DosPacket *packet = AllocDosObject(DOS_STDPKT, NULL);
    BPTR lock = DupLockFromFH(input);
    BPTR duplicate = lock ? OpenFromLock(lock) : BNULL;
    APTR blocks[12];
    ULONG sizes[12], count = 0;
    BOOL fragmented = FALSE, unlocked = FALSE, reopened = FALSE, closed = FALSE;
    BOOL pending = FALSE, timed_out = FALSE;
    LONG error = -1;

    Write(Output(), message, sizeof(message) - 1);
    if (lock && !duplicate)
        UnLock(lock);
    if (reply && packet && duplicate)
    {
        BPTR extra, file;

        count = fragment(blocks, sizes, sizeof(blocks) / sizeof(*blocks));
        fragmented = AvailMem(MEMF_PUBLIC | MEMF_LARGEST) < 8192;
        packet->dp_Type = ACTION_WAIT_CHAR;
        packet->dp_Arg1 = 500000;
        SendPkt(packet, stream->fh_Type, reply);
        Delay(5);

        /* ACTION_COPY_DIR_FH, then ACTION_FREE_LOCK */
        extra = DupLockFromFH(input);
        unlocked = extra && UnLock(extra);
        /* ACTION_COPY_DIR_FH, ACTION_FH_FROM_LOCK, then ACTION_END */
        extra = DupLockFromFH(input);
        file = extra ? OpenFromLock(extra) : BNULL;
        if (extra && !file)
            UnLock(extra);
        reopened = file && Close(file);
        /* The last packet of the duplicate stream */
        SetIoErr(0);
        closed = Close(duplicate);
        error = IoErr();
        duplicate = BNULL;

        pending = GetMsg(reply) == NULL;
        if (pending)
        {
            WaitPort(reply);
            GetMsg(reply);
        }
        timed_out = packet->dp_Res1 == DOSFALSE;
        while (count > 0)
        {
            --count;
            FreeMem(blocks[count], sizes[count]);
        }
    }
    if (duplicate)
        Close(duplicate);
    if (packet)
        FreeDosObject(DOS_STDPKT, packet);
    DeleteMsgPort(reply);
    bug("BOOT CONSOLE CLOSE: fragmented %ld, pending %ld, unlock %ld, reopen %ld, close %ld (error %ld), timeout %ld\n",
        (LONG)fragmented, (LONG)pending, (LONG)unlocked, (LONG)reopened, (LONG)closed, error,
        (LONG)timed_out);
    return fragmented && pending && unlocked && reopened && closed && error == 0 && timed_out;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "reset") == 0)
    {
        BOOL passed = test_reset();
        bug("BOOT CONSOLE RESET: %s\n", passed ? "pass" : "fail");
        return passed ? RETURN_OK : RETURN_FAIL;
    }
    BOOL wait = argc > 1 && strcmp(argv[1], "wait") == 0;
    BOOL close = argc > 1 && strcmp(argv[1], "close") == 0;
    BOOL passed = wait ? test_wait() : close ? test_close() : test_break();
    bug("BOOT CONSOLE %s: %s\n", wait ? "WAIT" : close ? "CLOSE" : "BREAK",
        passed ? "pass" : "fail");
    *(volatile UWORD *)0xdff1be = (wait ? 0xbcf : close ? 0xbd1 : 0xbcc) + (passed ? 0 : 1);
    return passed ? RETURN_OK : RETURN_FAIL;
}
