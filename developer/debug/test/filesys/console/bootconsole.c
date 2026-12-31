/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run from Startup-Sequence. The default case expects Ctrl-C after the
    prompt. The "wait" case expects a character after the first timeout.
    The "close" case needs no input: it opens, duplicates and closes
    streams while a wait is outstanding.
    Run each stack case as the first command on a 1 MiB floppy boot
    with no prior output, so the first Write opens the AUTO window.
    "loan" checks direct use of a 4 KiB caller. "stack" exercises a 2 KiB
    caller while the initial Shell is suspended. "child" runs the same
    write in another process, which must not use the owner's stack.
    "pressure" leaves too little Chip RAM to open the screen.
    "worker" expects "hello" followed by Return after the first timeout.
    "cleanup" and "fragment" expect the close gadget or Right-Amiga-Q
    during a read, then "hello" and Return when the window reopens.
    "fragment" holds the large free ranges until the close completes.
    "shared" expects "hello" followed by Return at least three seconds
    after the prompt, so the child can write and time out while Read waits.
    "REMOVE" removes input.device. Use a disposable emulator and reboot.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

static const char first_line[] = "First output from a small stack\n";

static IPTR first_write(BPTR output)
{
    return Write(output, (APTR)first_line, sizeof(first_line) - 1);
}

/* Observe real screen creation without patching the library or inferring
 * a stack switch from the depth of a particular rendering path. */
static APTR observed_lower;
static ULONG observed_size;

AROS_UFH0(static IPTR, before_screen)
{
    AROS_USERFUNC_INIT
    struct Task *task = FindTask(NULL);
    observed_lower = task->tc_SPLower;
    observed_size = (UBYTE *)task->tc_SPUpper - (UBYTE *)task->tc_SPLower;
    return 0;
    AROS_USERFUNC_EXIT
}

enum stack_case { measure_only, direct_write, shell_stack, child_stack, no_chip };
static APTR shell_lower;

static BOOL test_stack(ULONG usable, ULONG budget, enum stack_case mode)
{
    enum { guard = 8192 };
    struct StackSwapStruct swap;
    struct StackSwapArgs args = {0};
    BPTR output = Output();
    struct FileHandle *stream = BADDR(output);
    struct Task *caller = FindTask(NULL);
    ULONG signals = caller->tc_SigAlloc;
    UBYTE *memory;
    LONG written;
    ULONG i;
    struct Hook hook = { .h_Entry = (APTR)AROS_ASMSYMNAME(before_screen) };
    struct TagItem tags[] = {
        { SNA_Notify, SNOTIFY_BEFORE_OPENSCREEN },
        { SNA_Hook, (IPTR)&hook },
        { TAG_DONE, 0 }
    };
    APTR notify = NULL;
    BOOL ok = TRUE;
    APTR block = NULL;
    ULONG size = 0;

    if (!stream || !stream->fh_Type || stream->fh_Type->mp_Flags != PA_CALL)
        return FALSE;
    /* Provide real storage below the stack so an overrun is observable
     * without damaging the allocator or neighbouring objects. */
    memory = AllocMem(guard + usable, MEMF_ANY);
    if (!memory)
        return FALSE;
    memset(memory, 0xa5, guard + usable);
    swap.stk_Lower = memory + guard;
    swap.stk_Upper = memory + guard + usable;
    swap.stk_Pointer = swap.stk_Upper;
    args.Args[0] = output;
    if (mode == no_chip)
    {
        ULONG largest = AvailMem(MEMF_CHIP | MEMF_LARGEST);
        if (largest <= 16384 || !(block = AllocMem(size = largest - 16384, MEMF_CHIP)))
        {
            FreeMem(memory, guard + usable);
            return FALSE;
        }
    }
    else if (mode != measure_only)
    {
        observed_lower = NULL;
        observed_size = 0;
        notify = StartScreenNotifyTagList(tags);
        if (!notify)
        {
            FreeMem(memory, guard + usable);
            return FALSE;
        }
    }
    written = NewStackSwap(&swap, first_write, &args);
    /* A delayed open must not leave the command owning the window's
     * signals. The Shell would free them when the command returns. */
    if (caller->tc_SigAlloc != signals)
    {
        bug("BOOT CONSOLE STACK: signal mask changed from %lx to %lx\n",
            signals, caller->tc_SigAlloc);
        ok = FALSE;
    }
    if (block)
    {
        ok &= written == -1 && IoErr() == ERROR_NO_FREE_STORE;
        FreeMem(block, size);
    }
    if (notify)
    {
        while (!EndScreenNotify(notify))
            Delay(1);
        BOOL direct = observed_lower == memory + guard;
        bug("BOOT CONSOLE STACK: direct %ld, screen stack %lu bytes\n", (LONG)direct, observed_size);
        if (mode == direct_write)
            ok &= direct && observed_size == usable;
        else
            ok &= !direct && observed_size == 4096 &&
                 (mode == shell_stack ? observed_lower == shell_lower : observed_lower != shell_lower);
    }
    for (i = 0; i < guard + usable && memory[i] == 0xa5; ++i)
        ;
    FreeMem(memory, guard + usable);
    bug("BOOT CONSOLE STACK: wrote %ld bytes, overrun %lu bytes, used %lu bytes\n",
        written, i < guard ? guard - i : 0, guard + usable - i);
    return ok && (mode == no_chip || written == sizeof(first_line) - 1) &&
           i >= guard && guard + usable - i <= budget;
}

static volatile BOOL child_passed;

static LONG child_write(void)
{
    child_passed = test_stack(2048, 608, child_stack);
    return child_passed ? RETURN_OK : RETURN_FAIL;
}

static BOOL test_direct(void)
{
    struct FileHandle *stream = BADDR(Output());
    struct Window *win;
    struct InfoData info __attribute__((aligned(4))) = {0};
    BOOL opened = test_stack(8192, 3200, measure_only);

    if (!stream || !DoPkt(stream->fh_Type, ACTION_DISK_INFO, MKBADDR(&info), 0, 0, 0, 0))
        return FALSE;
    win = (struct Window *)info.id_VolumeNode;
    if (!win || !win->MenuStrip || !win->MenuStrip->NextMenu)
        return FALSE;
    return test_stack(4096, 2304, measure_only) && opened;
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

static BOOL test_cleanup(BOOL pressure)
{
    struct Task *owner = FindTask(NULL);
    struct FileHandle *stream = BADDR(Input());
    struct InfoData info __attribute__((aligned(4))) = {0};
    APTR blocks[12];
    ULONG sizes[12], count = 0, signals, before, after;
    LONG first, second;
    char line[16];
    static const char prompt[] = "Close this window, then type hello when it reopens\n";

    if (!stream || Write(Output(), prompt, sizeof(prompt) - 1) != sizeof(prompt) - 1 ||
        !DoPkt(stream->fh_Type, ACTION_DISK_INFO, MKBADDR(&info), 0, 0, 0, 0) ||
        !info.id_VolumeNode)
        return FALSE;
    signals = owner->tc_SigAlloc;
    before = AvailMem(MEMF_PUBLIC);
    if (pressure)
        count = fragment(blocks, sizes, sizeof(blocks) / sizeof(*blocks));
    BOOL ready = !pressure || AvailMem(MEMF_PUBLIC | MEMF_LARGEST) < 8192;
    first = Read(Input(), line, sizeof(line));
    while (count)
    {
        --count;
        FreeMem(blocks[count], sizes[count]);
    }

    BOOL closed = DoPkt(stream->fh_Type, ACTION_DISK_INFO, MKBADDR(&info), 0, 0, 0, 0) &&
        !info.id_VolumeNode && owner->tc_SigAlloc == signals;
    /* A write here would hide a failure to reopen on Read alone. If
     * Close was missed, the first Read already consumed the test line. */
    second = first == 0 ? Read(Input(), line, sizeof(line)) : -1;
    after = AvailMem(MEMF_PUBLIC);
    bug("BOOT CONSOLE CLEANUP: ready %ld first %ld closed %ld second %ld cost %ld\n",
        (LONG)ready, first, (LONG)closed, second, (LONG)(before - after));
    /* Allow ordinary window and buffer variation, but not another
     * resident 6 KiB stack after the window has been reopened. */
    return ready && first == 0 && closed && second == 6 && !memcmp(line, "hello\n", 6) &&
        owner->tc_SigAlloc == signals && after + 4096 >= before &&
        DoPkt(stream->fh_Type, ACTION_DISK_INFO, MKBADDR(&info), 0, 0, 0, 0) &&
        info.id_VolumeNode;
}

static BPTR shared_input, shared_output;

static LONG shared_writer(void)
{
    Delay(50);
    if (Write(shared_output, "child\n", 6) == 6)
    {
        SetIoErr(0);
        child_passed = !WaitForChar(shared_input, 200000) && !IoErr();
    }
    return 0;
}

/* A synchronous reader must not block other clients. The timed wait
 * also exercises handover while the owner's read is still outstanding. */
static BOOL test_shared(void)
{
    char line[16];
    struct Process *child;
    ULONG id;

    shared_input = Input();
    shared_output = Output();
    if (Write(shared_output, "Wait for child\n", 15) != 15)
        return FALSE;
    child = CreateNewProcTags(NP_Entry, (IPTR)shared_writer,
        NP_NotifyOnDeath, TRUE, TAG_DONE);
    if (!child)
        return FALSE;
    id = GetETask(&child->pr_Task)->et_UniqueID;
    LONG count = Read(shared_input, line, sizeof(line));
    BOOL timely = child_passed;
    ChildWait(id);
    ChildFree(id);
    return timely && count == 6 && !memcmp(line, "hello\n", 6);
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

/* With plenty of memory the first wait hands the synchronous port to
 * the full editor. Check both the handover and the worker's footprint. */
static BOOL test_worker(void)
{
    struct FileHandle *stream = BADDR(Input());
    struct MsgPort *port = stream ? stream->fh_Type : NULL;
    ULONG size = 0;
    char line[16];
    static const char prompt[] = "Waiting for hello\n";

    if (!port || port->mp_Flags != PA_CALL ||
        Write(Output(), prompt, sizeof(prompt) - 1) != sizeof(prompt) - 1 ||
        WaitForChar(Input(), 200000))
        return FALSE;
    Forbid();
    if (port->mp_Flags == PA_SIGNAL && port->mp_SigTask)
    {
        struct Task *task = port->mp_SigTask;
        size = (UBYTE *)task->tc_SPUpper - (UBYTE *)task->tc_SPLower;
    }
    Permit();
    bug("BOOT CONSOLE WORKER: %lu bytes, ready for input\n", size);
    if (!WaitForChar(Input(), 30000000))
        return FALSE;
    LONG count = Read(Input(), line, sizeof(line));
    BOOL ok = count == 6 && !memcmp(line, "hello\n", 6) &&
              Write(Output(), line, count) == count;
    bug("BOOT CONSOLE WORKER: read %ld, echo %ld\n", count, (LONG)ok);
    return ok && size && size <= 6144;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "shared"))
    {
        BOOL passed = test_shared();
        bug("BOOT CONSOLE SHARED: %s\n", passed ? "pass" : "fail");
        return passed ? RETURN_OK : RETURN_FAIL;
    }
    if (argc > 1 && (!strcmp(argv[1], "cleanup") || !strcmp(argv[1], "fragment")))
    {
        BOOL passed = test_cleanup(!strcmp(argv[1], "fragment"));
        bug("BOOT CONSOLE CLEANUP: %s\n", passed ? "pass" : "fail");
        return passed ? RETURN_OK : RETURN_FAIL;
    }
    if (argc > 1 && !strcmp(argv[1], "worker"))
    {
        BOOL passed = test_worker();
        bug("BOOT CONSOLE WORKER: %s\n", passed ? "pass" : "fail");
        return passed ? RETURN_OK : RETURN_FAIL;
    }
    if (argc > 1 && (!strcmp(argv[1], "stack") || !strcmp(argv[1], "direct") ||
                     !strcmp(argv[1], "loan") || !strcmp(argv[1], "REMOVE") ||
                     !strcmp(argv[1], "child") || !strcmp(argv[1], "pressure")))
    {
        struct Process *self = (struct Process *)FindTask(NULL);
        BOOL passed;
        shell_lower = (UBYTE *)BADDR(self->pr_StackBase) - self->pr_StackSize;
        if (!strcmp(argv[1], "REMOVE"))
        {
            struct Task *worker;
            Forbid();
            worker = FindTask("input.device");
            if (worker)
                RemTask(worker);
            Permit();
            passed = worker && test_stack(4096, 3200, direct_write);
        }
        else if (!strcmp(argv[1], "loan"))
            passed = test_stack(4096, 3200, direct_write);
        else if (!strcmp(argv[1], "pressure"))
            passed = test_stack(4096, 3456, no_chip);
        else if (!strcmp(argv[1], "child"))
            passed = CreateNewProcTags(NP_Entry, (IPTR)child_write, NP_Synchronous, TRUE,
                NP_Output, Output(), NP_CloseOutput, FALSE, TAG_DONE) && child_passed;
        else
            passed = !strcmp(argv[1], "direct") ? test_direct() : test_stack(2048, 480, shell_stack);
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
