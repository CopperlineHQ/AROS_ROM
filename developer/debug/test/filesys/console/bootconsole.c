/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run from Startup-Sequence. The default case expects Ctrl-C after the
    prompt. The "wait" case expects a character after the first timeout.
    The "close" case needs no input: it opens, duplicates and closes
    streams while a wait is outstanding.
    Run "stack" as the first command on a 1 MiB floppy boot with
    no prior output, so the first Write opens the AUTO window.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static const char first_line[] = "First output from a small stack\n";

static IPTR first_write(BPTR output)
{
    return Write(output, (APTR)first_line, sizeof(first_line) - 1);
}

static BOOL test_stack(void)
{
    enum { guard = 8192, usable = 2048 };
    struct StackSwapStruct swap;
    struct StackSwapArgs args = {0};
    BPTR output = Output();
    struct FileHandle *stream = BADDR(output);
    UBYTE *memory;
    LONG written;
    ULONG i;

    if (!stream || !stream->fh_Type || stream->fh_Type->mp_Flags != PA_CALL)
        return FALSE;
    /* Provide real storage below the stack so an overrun is observable
     * without damaging the allocator or neighbouring objects. */
    memory = AllocMem(guard + usable, MEMF_ANY);
    if (!memory)
        return FALSE;
    memset(memory, 0xa5, guard);
    swap.stk_Lower = memory + guard;
    swap.stk_Upper = memory + guard + usable;
    swap.stk_Pointer = swap.stk_Upper;
    args.Args[0] = output;
    written = NewStackSwap(&swap, first_write, &args);
    for (i = 0; i < guard && memory[i] == 0xa5; ++i)
        ;
    FreeMem(memory, guard + usable);
    bug("BOOT CONSOLE STACK: wrote %ld bytes, overrun %lu bytes\n",
        written, guard - i);
    return written == sizeof(first_line) - 1 && i == guard;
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
    if (argc > 1 && strcmp(argv[1], "stack") == 0)
    {
        BOOL passed = test_stack();
        bug("BOOT CONSOLE STACK: %s\n", passed ? "pass" : "fail");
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
