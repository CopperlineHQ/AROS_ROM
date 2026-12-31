/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <devices/input.h>
#include <exec/interrupts.h>
#include <intuition/intuitionbase.h>
#include <proto/keymap.h>

#define BOOT_CON_DEVICE_SIGNAL SIGBREAKF_CTRL_E
#define BOOT_CON_DEVICE_SIGBIT SIGBREAKB_CTRL_E

/* Lives on the blocked owner's stack. The regular handler can outlive
 * both the read and the boot console, so record handover here. */
struct NativeRead
{
    struct DosPacket *packet;
    BOOL transferred;
};

/* Keep the packet port and file handles valid across both first window
 * use and the handover to a separate DOS process. */
struct NativeBootCon
{
    struct MsgPort endpoint;
    struct filehandle *file;
    struct Task *owner;
    struct StackSwapStruct **bootSwap;
    STRPTR banner;
    struct Interrupt break_handler;
    struct Library *keymap;
    BYTE window_signal;
    BYTE app_signal;
    BOOL auto_window;
    BOOL starting;
    BOOL close_pending;
    struct NativeRead *owner_read;
    BOOL dispatching;
    BOOL watching_input;
    struct Task *input_worker;
    struct MsgPort editor_replies;
    APTR editor_state;
    UBYTE editor_kind;
    struct Task *editor_window_owner;
    UBYTE editor_window_signal;
    struct Task *timer_owner;
    UBYTE timer_signal;
    struct DosPacket *waiting;
    struct MsgPort *watch_window;
    struct Task *watch_owner;
    UBYTE watch_signal;
    UWORD key_bytes;
    UBYTE device_bytes[CONSOLEBUFFER_SIZE];
};

/* During a silent script there is no console unit to translate Ctrl-C
 * through Ctrl-F. Leave events alone when an application owns the screen. */
AROS_UFH2(static struct InputEvent *, NativeConBreakKeys,
    AROS_UFHA(struct InputEvent *, events, A0),
    AROS_UFHA(struct NativeBootCon *, state, A1))
{
    AROS_USERFUNC_INIT
    struct filehandle *fh = state->file;
    struct Library *KeymapBase = state->keymap;

    if (!IntuitionBase->FirstScreen && fh->breaktask)
    {
        for (struct InputEvent *ie = events; ie; ie = ie->ie_NextEvent)
        {
            UBYTE key[80];
            if (ie->ie_Class != IECLASS_RAWKEY || (ie->ie_Code & IECODE_UP_PREFIX))
                continue;
            if (!fh->worker_reply && !(ie->ie_Qualifier & IEQUALIFIER_CONTROL))
                continue;
            LONG bytes = MapRawKey(ie, key, sizeof(key), NULL);
            if (bytes <= 0)
                continue;
            if (!fh->worker_reply)
            {
                if (bytes == 1 && key[0] >= 3 && key[0] <= 6)
                    Signal(fh->breaktask, SIGBREAKF_CTRL_C << (key[0] - 3));
                continue;
            }

            /* A first read can arrive after the caller has exhausted
             * contiguous Chip RAM. Feed the usual editor without a window. */
            if (ie->ie_Qualifier == IEQUALIFIER_RCOMMAND && bytes == 1 && key[0] == 'v')
            {
                memcpy(key, "\x9b" "0 v", 4);
                bytes = 4;
            }
            if (state->key_bytes + bytes <= CONSOLEBUFFER_SIZE)
            {
                CopyMem(key, state->device_bytes + state->key_bytes, bytes);
                state->key_bytes += bytes;
                Signal(state->input_worker, BOOT_CON_DEVICE_SIGNAL);
            }
        }
    }
    return events;
    AROS_USERFUNC_EXIT
}

static BOOL NativeConBreakHandler(struct NativeBootCon *state, UWORD command)
{
    struct MsgPort reply = {0};
    struct IOStdReq request = {0};

    /* A child may open the window. Wait on the calling task and require
     * no allocation to detach the handler before its state is released. */
    reply.mp_Node.ln_Type = NT_MSGPORT;
    reply.mp_SigTask = FindTask(NULL);
    reply.mp_SigBit = SIGB_SINGLE;
    NEWLIST(&reply.mp_MsgList);
    request.io_Message.mn_ReplyPort = &reply;
    request.io_Message.mn_Length = sizeof(request);
    request.io_Device = state->file->inputbase;
    request.io_Command = command;
    request.io_Data = &state->break_handler;
    return DoIO((struct IORequest *)&request) == 0;
}

static void NativeConReleaseBanner(struct NativeBootCon *state)
{
    if (!state->banner)
        return;
    NativeConBreakHandler(state, IND_REMHANDLER);
    CloseLibrary(state->keymap);
    state->keymap = NULL;
    FreeVec(state->banner);
    state->banner = NULL;
}

static void NativeConAdoptPort(struct MsgPort *port, struct Task *owner, BYTE bit)
{
    if (!port)
        return;

    Disable();
    BYTE temporary = port->mp_SigBit;
    port->mp_SigTask = owner;
    port->mp_SigBit = bit;
    BOOL pending = !IsListEmpty(&port->mp_MsgList);
    Enable();
    FreeSignal(temporary);
    if (pending)
        Signal(owner, 1UL << bit);
}

static BOOL NativeConCreateWindow(struct NativeBootCon *state)
{
    struct filehandle *fh = state->file;

    /* The deferred banner is a one-time write. Every subsequent AUTO
     * window needs the same signal reservations as the first one. */
    if (state->banner ? MakeConWindow(fh) != 0 : !MakeSureWinIsOpen(fh))
        return FALSE;
    if (state->auto_window)
    {
        NativeConAdoptPort(fh->window->UserPort, state->owner, state->window_signal);
        NativeConAdoptPort(fh->appmsgport, state->owner, state->app_signal);
    }
    if (state->banner)
    {
        do_write(fh, state->banner, strlen(state->banner));
        NativeConReleaseBanner(state);
    }
    return TRUE;
}

static LONG RunConsole(struct ExecBase *SysBase, APTR bootstrap);
static void NativeConWatchInput(struct NativeBootCon *, struct ExecBase *);

static IPTR NativeConWindowIO(struct NativeBootCon *state, struct DosPacket *write)
{
    struct filehandle *fh = state->file;

    if (!fh->window && !NativeConCreateWindow(state))
        return FALSE;
    if (write)
    {
        fh->breaktask = write->dp_Port->mp_SigTask;
        NativeConWatchInput(state, SysBase);
        do_write(fh, (APTR)write->dp_Arg2, write->dp_Arg3);
    }
    return TRUE;
}

/* Keep the swap descriptors off the caller's stack during AllocMem and
 * FreeMem. They are only live for the duration of NewStackSwap. */
static BOOL __attribute__((noinline)) NativeConSwapWindowIO(struct NativeBootCon *state,
    struct DosPacket *write, UBYTE *stack, ULONG size)
{
    struct StackSwapStruct swap = { stack, stack + size, stack + size };
    struct StackSwapArgs args = {{ (IPTR)state, (IPTR)write }};

    return NewStackSwap(&swap, NativeConWindowIO, &args);
}

/* PA_CALL runs on the sender's stack. The guarded first Write uses
 * about 3 KiB including the frames above this check, even without the
 * input worker. Leave room for setup on a 4 KiB CLI stack. A private
 * stack outside Exec's bounds has no known amount of space left. */
static BOOL NativeConOpenWindow(struct NativeBootCon *state, struct DosPacket *write)
{
    ULONG needed = state->file->window ? 3072 : 3456;
    struct Task *task = FindTask(NULL);
    IPTR sp = (IPTR)AROS_GET_SP;
    UBYTE *stack;
    BOOL opened;

    if (sp >= (IPTR)task->tc_SPLower + needed && sp <= (IPTR)task->tc_SPUpper)
        return NativeConWindowIO(state, write);

    /* Only the owner may use the dormant C shell stack. Never infer
     * space from the registered bounds of a command running on a private
     * stack. The original process bounds and saved SP must agree, and
     * the live caller must be outside that allocation. Packet dispatch
     * and direct reads serialize access until NewStackSwap returns. */
    needed = state->file->window ? 3072 : 4096;
    if (task == state->owner && *state->bootSwap)
    {
        const struct StackSwapStruct *saved = *state->bootSwap;
        struct Process *owner = (struct Process *)task;
        IPTR lower = (IPTR)saved->stk_Lower, upper = (IPTR)saved->stk_Upper;
        IPTR suspended = (IPTR)saved->stk_Pointer;

        if (upper == (IPTR)BADDR(owner->pr_StackBase) &&
            upper - lower == owner->pr_StackSize && (sp < lower || sp > upper) &&
            suspended >= lower + needed && suspended <= upper)
            return NativeConSwapWindowIO(state, write, (UBYTE *)lower, needed);
    }

    stack = AllocMem(needed, MEMF_ANY);
    if (!stack)
        return FALSE;
    opened = NativeConSwapWindowIO(state, write, stack, needed);
    FreeMem(stack, needed);
    return opened;
}

static void NativeConStopWatching(struct NativeBootCon *, struct ExecBase *);
static void NativeConNotifyInput(struct NativeBootCon *, struct ExecBase *);

AROS_UFH3(static LONG, NativeConProcess,
    AROS_UFHA(STRPTR, argument, A0),
    AROS_UFHA(ULONG, length, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT
    return RunConsole(SysBase, FindTask(NULL)->tc_UserData);
    AROS_USERFUNC_EXIT
}

static void bindBootPort(struct MsgPort *port, struct Task *task, BOOL reserved)
{
    if (port)
    {
        /* These ports were allocated by the boot CLI. Transfer them
         * with interrupts disabled so neither task can race the signal. */
        if (!reserved && (port->mp_Flags & PF_ACTION) == PA_SIGNAL && port->mp_SigTask && port->mp_SigBit < 32)
            ((struct Task *)port->mp_SigTask)->tc_SigAlloc &= ~(1UL << port->mp_SigBit);
        port->mp_SigTask = task;
        port->mp_SigBit = AllocSignal(-1);
    }
}

static void bindBootConsole(struct NativeBootCon *state, struct Task *task)
{
    struct filehandle *fh = state->file;
    struct MsgPort *window = fh->window ? fh->window->UserPort : NULL;
    struct MsgPort *ports[] = {fh->conreadmp, fh->conwritemp, fh->timermp, fh->appmsgport, window};
    unsigned index;
    ULONG pending = 0;

    /* Each port was previously owned by the boot CLI. Publish the new
     * owner and signal bits together so input cannot observe stale bits. */
    Disable();
    for (index = 0; index < sizeof(ports)/sizeof(ports[0]); ++index)
    {
        bindBootPort(ports[index], task, state->auto_window);
        if (ports[index] && !IsListEmpty(&ports[index]->mp_MsgList))
            pending |= 1UL << ports[index]->mp_SigBit;
    }
    bindBootPort(&state->endpoint, task, FALSE);
    state->endpoint.mp_Flags = PA_SIGNAL;
    fh->contask = task;
    Enable();
    Signal(task, pending | (1UL << state->endpoint.mp_SigBit));
}

static void NativeConReply(struct NativeBootCon *state, struct DosPacket *dp, SIPTR value, LONG error)
{
    struct MsgPort *reply = dp->dp_Port;
    dp->dp_Res1 = value;
    dp->dp_Res2 = error;
    dp->dp_Port = &state->endpoint;
    PutMsg(reply, dp->dp_Link);
}

static BOOL NativeConStart(struct NativeBootCon *state)
{
    struct filehandle *fh = state->file;

    Forbid();
    if (state->starting)
    {
        Permit();
        return TRUE;
    }
    state->starting = TRUE;
    /* The window is already open at handover. The editor runs on a
     * separate DOS stack, independent of the command using the console. */
    if (!CreateNewProcTags(NP_Entry, (IPTR)NativeConProcess, NP_Name, (IPTR)"CON",
        NP_StackSize, 6144, NP_Priority, CONTASK_PRIORITY, NP_UserData, (IPTR)state,
        NP_Input, BNULL, NP_Output, BNULL, NP_Error, BNULL,
        NP_CurrentDir, BNULL, NP_HomeDir, BNULL, NP_CopyVars, FALSE, TAG_DONE))
    {
        state->starting = FALSE;
        Permit();
        return FALSE;
    }
    NativeConStopWatching(state, SysBase);
    Permit();
    return TRUE;
}

static BOOL NativeConStartDeviceRead(struct NativeBootCon *, struct DosPacket *, struct ExecBase *);

/* Opening, duplicating and closing a stream only counts references. Both
 * the packet handler and the input worker answer these packets here, so a
 * stream can close while a read waits for input. A last ACTION_END is left
 * to the caller: it closes the console. */
static BOOL NativeConReference(struct NativeBootCon *state, struct DosPacket *dp,
    SIPTR *value, LONG *error)
{
    struct filehandle *fh = state->file;
    struct FileHandle *stream;
    struct FileLock *lock;

    switch (dp->dp_Type)
    {
    case ACTION_FH_FROM_LOCK:
        lock = BADDR(dp->dp_Arg2);
        if (!lock || lock->fl_Task != &state->endpoint || lock->fl_Key != (IPTR)fh)
        {
            *value = DOSFALSE;
            *error = ERROR_OBJECT_NOT_FOUND;
            return TRUE;
        }
        FreeMem(lock, sizeof(*lock));
        --fh->usecount;
        /* Fall through. */
    case ACTION_FINDINPUT:
    case ACTION_FINDUPDATE:
    case ACTION_FINDOUTPUT:
        stream = BADDR(dp->dp_Arg1);
        stream->fh_Interactive = DOSTRUE;
        stream->fh_Arg1 = (IPTR)fh;
        stream->fh_Type = &state->endpoint;
        ++fh->usecount;
        fh->breaktask = dp->dp_Port->mp_SigTask;
        return TRUE;
    case ACTION_COPY_DIR_FH:
        lock = AllocMem(sizeof(*lock), MEMF_PUBLIC | MEMF_CLEAR);
        if (lock)
        {
            lock->fl_Task = &state->endpoint;
            lock->fl_Key = (IPTR)fh;
            lock->fl_Access = ACCESS_READ;
            ++fh->usecount;
            *value = MKBADDR(lock);
        }
        else
        {
            *value = DOSFALSE;
            *error = ERROR_NO_FREE_STORE;
        }
        return TRUE;
    case ACTION_FREE_LOCK:
        lock = BADDR(dp->dp_Arg1);
        FreeMem(lock, sizeof(*lock));
        --fh->usecount;
        return TRUE;
    case ACTION_END:
        if (fh->usecount <= 1)
            return FALSE;
        --fh->usecount;
        return TRUE;
    default:
        return FALSE;
    }
}

AROS_UFH2(static void, NativeConPackets,
    AROS_UFHA(struct MsgPort *, port, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT
    struct NativeBootCon *state = (struct NativeBootCon *)port;
    struct filehandle *fh = state->file;
    struct Message *message;

    Forbid();
    if (state->dispatching || state->starting || state->owner_read || port->mp_Flags != PA_CALL)
    {
        Permit();
        return;
    }
    state->dispatching = TRUE;
    for (;;)
    {
        message = GetMsg(port);
        if (!message)
        {
            state->dispatching = FALSE;
            NativeConNotifyInput(state, SysBase);
            Permit();
            break;
        }
        Permit();
        struct DosPacket *dp = (struct DosPacket *)message->mn_Node.ln_Name;
        SIPTR value = DOSTRUE;
        LONG error = 0;

        if (NativeConReference(state, dp, &value, &error))
        {
            NativeConReply(state, dp, value, error);
            Forbid();
            continue;
        }
        switch (dp->dp_Type)
        {
        case ACTION_WRITE:
            if (dp->dp_Arg3 < 0)
            {
                value = -1;
                error = ERROR_BAD_NUMBER;
                break;
            }
            value = dp->dp_Arg3;
            if (value && !NativeConOpenWindow(state, dp))
            {
                value = -1;
                error = ERROR_NO_FREE_STORE;
            }
            else if (value)
            {
                value = fh->conwriteio.io_Actual;
                if (fh->conwriteio.io_Error || value == 0)
                {
                    value = -1;
                    error = ERROR_WRITE_PROTECTED;
                }
            }
            break;
        case ACTION_CHANGE_SIGNAL:
            error = (SIPTR)fh->breaktask;
            if (dp->dp_Arg2)
                fh->breaktask = (struct Task *)dp->dp_Arg2;
            break;
        case ACTION_DISK_INFO:
            {
                struct InfoData *info = BADDR(dp->dp_Arg1);
                /* Legacy clients use this packet to get the console unit
                 * before writing anything, for example to install a keymap. */
                if (state->banner)
                {
                    if (!NativeConOpenWindow(state, NULL))
                    {
                        value = DOSFALSE;
                        error = ERROR_NO_FREE_STORE;
                        break;
                    }
                    NativeConWatchInput(state, SysBase);
                }
                memset(info, 0, sizeof(*info));
                info->id_DiskType = fh->flags & FHFLG_RAW ? AROS_MAKE_ID('R','A','W',0) : AROS_MAKE_ID('C','O','N',0);
                info->id_VolumeNode = (BPTR)fh->window;
                info->id_InUse = (IPTR)fh->conreadio;
                break;
            }
        case ACTION_IS_FILESYSTEM:
            value = DOSFALSE;
            break;
        case ACTION_INHIBIT:
            break;
        case ACTION_SEEK:
            error = ERROR_ACTION_NOT_KNOWN;
            break;
        case ACTION_END:
            if (--fh->usecount <= 0)
            {
                NativeConReleaseBanner(state);
                NativeConStopWatching(state, SysBase);
                if (fh->flags & FHFLG_ASYNCCONSOLEREAD)
                {
                    AbortIO(ioReq(fh->conreadio));
                    WaitIO(ioReq(fh->conreadio));
                }
                close_con(fh);
                NativeConReply(state, dp, DOSTRUE, 0);
                FreeVec(state);
                return;
            }
            break;
        default:
        {
            /* Reads can use the keyboard directly when the application
             * has left too little contiguous Chip RAM for a screen. */
            BOOL input = dp->dp_Type == ACTION_READ || dp->dp_Type == ACTION_WAIT_CHAR;
            BOOL windowless = state->banner && input && !IntuitionBase->FirstScreen &&
                AvailMem(MEMF_CHIP | MEMF_LARGEST) < 8192;
            if (state->banner && !windowless && !NativeConOpenWindow(state, NULL) && !input)
            {
                value = dp->dp_Type == ACTION_READ ? -1 : DOSFALSE;
                error = ERROR_NO_FREE_STORE;
                break;
            }
            /* Requeue the original packet for the normal handler; no file
             * position or packet fields have changed at this point. */
            Forbid();
            AddHead(&port->mp_MsgList, &message->mn_Node);
            if (NativeConStartDeviceRead(state, dp, SysBase) ||
                (!state->banner && NativeConStart(state)))
            {
                state->dispatching = FALSE;
                Permit();
                return;
            }
            Remove(&message->mn_Node);
            Permit();
            value = dp->dp_Type == ACTION_READ || dp->dp_Type == ACTION_WRITE ? -1 : DOSFALSE;
            error = ERROR_NO_FREE_STORE;
            break;
        }
        }
        NativeConReply(state, dp, value, error);
        Forbid();
    }
    AROS_USERFUNC_EXIT
}

BOOL NativeDeferBootBanner(struct FileHandle *stream, STRPTR banner, ULONG *signals)
{
    struct NativeBootCon *state = (struct NativeBootCon *)stream->fh_Type;
    struct filehandle *fh = state->file;

    if (fh->window || state->banner)
        return FALSE;
    /* The Shell checks the signal mask around each RunCommand. Reserve
     * the port signals here so first use cannot charge them to a command. */
    state->window_signal = AllocSignal(-1);
    state->app_signal = AllocSignal(-1);
    if (state->window_signal < 0 || state->app_signal < 0)
        goto failed;
    state->keymap = TaggedOpenLibrary(TAGGEDOPEN_KEYMAP);
    if (!state->keymap)
        goto failed;
    state->break_handler.is_Node.ln_Type = NT_INTERRUPT;
    state->break_handler.is_Node.ln_Name = "Boot console break keys";
    state->break_handler.is_Code = (VOID_FUNC)NativeConBreakKeys;
    state->break_handler.is_Data = state;
    if (!NativeConBreakHandler(state, IND_ADDHANDLER))
        goto failed;
    *signals = (1UL << state->window_signal) | (1UL << state->app_signal) |
        (1UL << fh->conreadmp->mp_SigBit) | (1UL << fh->conwritemp->mp_SigBit) |
        (1UL << fh->timermp->mp_SigBit);
    state->auto_window = TRUE;
    state->banner = banner;
    return TRUE;

failed:
    CloseLibrary(state->keymap);
    state->keymap = NULL;
    FreeSignal(state->app_signal);
    FreeSignal(state->window_signal);
    return FALSE;
}

BOOL NativeOpenBootCon(struct FileHandle *stream, struct StackSwapStruct **bootSwap,
    struct ExecBase *SysBase)
{
    static const char name[] = "CON:////AROS/AUTO/CLOSE/SMART/BOOT";
    struct DeviceNode node = {0};
    struct DosPacket startup = {0};
    ULONG buffer[AROS_BSTR_MEMSIZE4LEN(sizeof(name))/sizeof(ULONG)];
    struct NativeBootCon *state = AllocVec(sizeof(*state), MEMF_PUBLIC | MEMF_CLEAR);
    struct Task *owner = FindTask(NULL);
    BPTR path = MKBADDR(buffer);
    LONG error;

    if (!state)
        return FALSE;
    CopyMem(name, AROS_BSTR_ADDR(path), sizeof(name));
    AROS_BSTR_setstrlen(path, sizeof(name)-1);
    startup.dp_Arg1 = path;
    startup.dp_Arg3 = MKBADDR(&node);
    state->file = open_con(&startup, &error);
    if (!state->file)
    {
        FreeVec(state);
        return FALSE;
    }
    state->file->dn = NULL;
    state->file->usecount = 1;
    state->file->breaktask = owner;
    /* A read may still be pending when the editor inserts pasted text. */
    state->file->worker_input = state->device_bytes;
    state->owner = owner;
    state->bootSwap = bootSwap;
    state->endpoint.mp_Node.ln_Type = NT_MSGPORT;
    state->endpoint.mp_Flags = PA_CALL;
    state->endpoint.mp_SigTask = (struct Task *)NativeConPackets;
    NEWLIST(&state->endpoint.mp_MsgList);
    stream->fh_Type = &state->endpoint;
    stream->fh_Arg1 = (IPTR)state->file;
    stream->fh_Interactive = DOSTRUE;
    return TRUE;
}

/* Only a synchronous read by the boot process has a caller that can
 * safely finish an AUTO close. Keep the normal packet path for other
 * readers, private stacks, custom wait hooks and asynchronous SendPkt. */
BOOL NativeBootConReadPacket(struct MsgPort *port, struct DosPacket *dp,
    struct MsgPort *reply, struct ExecBase *SysBase)
{
    struct NativeBootCon *state = (struct NativeBootCon *)port;
    struct Process *owner = (struct Process *)FindTask(NULL);
    struct filehandle *fh;
    struct NativeRead read = {dp, FALSE};
    struct MsgPort done = {0};
    IPTR sp = (IPTR)AROS_GET_SP;

    if (dp->dp_Type != ACTION_READ || dp->dp_Arg3 <= 0 ||
        owner->pr_Task.tc_Node.ln_Type != NT_PROCESS ||
        reply != &owner->pr_MsgPort || owner->pr_PktWait ||
        sp < (IPTR)owner->pr_Task.tc_SPLower + 3072 ||
        sp > (IPTR)owner->pr_Task.tc_SPUpper)
        return FALSE;

    Forbid();
    if (port->mp_Flags != PA_CALL || port->mp_SigTask != (struct Task *)NativeConPackets ||
        state->owner != &owner->pr_Task || !state->auto_window ||
        state->starting || state->dispatching || state->owner_read ||
        !IsListEmpty(&port->mp_MsgList) || (state->file->flags & FHFLG_RAW))
    {
        Permit();
        return FALSE;
    }
    fh = state->file;
    state->owner_read = &read;
    Permit();

    /* Leave the windowless low-memory path alone. The console may also
     * be reopening on Read without an intervening Write. */
    BOOL windowless = state->banner && !IntuitionBase->FirstScreen &&
        AvailMem(MEMF_CHIP | MEMF_LARGEST) < 8192;
    BOOL opened = fh->window || (!windowless && NativeConOpenWindow(state, NULL));

    Forbid();
    if (!opened || !NativeConStartDeviceRead(state, dp, SysBase))
    {
        state->owner_read = NULL;
        Permit();
        return FALSE;
    }

    /* Isolate the reply from any DOS calls made by CloseWindow. Use the
     * existing signal and keep the original message alive until DOS
     * receives it. Other writers can still run while this read waits. */
    done.mp_Node.ln_Type = NT_MSGPORT;
    done.mp_Flags = PA_SIGNAL;
    done.mp_SigBit = reply->mp_SigBit;
    done.mp_SigTask = state->owner;
    NEWLIST(&done.mp_MsgList);
    dp->dp_Port = &done;
    dp->dp_Link->mn_ReplyPort = &done;
    dp->dp_Link->mn_Node.ln_Name = (STRPTR)dp;
    AddHead(&port->mp_MsgList, &dp->dp_Link->mn_Node);
    Permit();
    WaitPort(&done);
    GetMsg(&done);
    if (read.transferred)
        goto finished;

    /* The input task restores the ports before releasing us. No new
     * packets can enter the callback until the window is gone. */
    if (state->close_pending)
    {
        if (fh->flags & FHFLG_ASYNCCONSOLEREAD)
        {
            AbortIO(ioReq(fh->conreadio));
            WaitIO(ioReq(fh->conreadio));
            fh->flags &= ~FHFLG_ASYNCCONSOLEREAD;
        }
        CloseDevice(ioReq(fh->conreadio));
        fh->flags &= ~FHFLG_CONSOLEDEVICEOPEN;
        close_con_window(fh);
        /* Deleting the ports releases their signals. They belong to
         * the boot shell until it exits, even with no window open. */
        AllocSignal(state->window_signal);
        AllocSignal(state->app_signal);
        state->close_pending = FALSE;
    }
    Forbid();
    state->owner_read = NULL;
    if (port->mp_Flags == PA_CALL)
    {
        if (fh->window)
            NativeConWatchInput(state, SysBase);
        if (!IsListEmpty(&port->mp_MsgList))
            AROS_UFC2NR(void, NativeConPackets,
                AROS_UFCA(struct MsgPort *, port, D0), AROS_UFCA(struct ExecBase *, SysBase, A6));
    }
    Permit();
finished:
    dp->dp_Link->mn_ReplyPort = reply;
    PutMsg(reply, dp->dp_Link);
    return TRUE;
}

/* The regular console.device task calls this between device events, after
 * dropping its I/O lock. Only work that can run in a plain Exec Task belongs
 * here. The original handler issues the same CMD_READ and edits the same
 * filehandle buffers. No process or additional stack is allocated. */
typedef void (*BootConDevicePump)(APTR, struct ExecBase *);
/* Weak: the ROM link resolves these against console.device and input.device.
 * A standalone con-handler leaves them NULL and never watches device input. */
struct Task *ConsoleBootConAttach(struct Device *, BootConDevicePump, APTR, struct ExecBase *)
    __attribute__((weak));
struct Task *InputBootConAttach(struct Device *, BootConDevicePump, APTR, struct ExecBase *)
    __attribute__((weak));
BOOL process_input_from_device_task(struct filehandle *fh);

static void NativeConDeviceRead(APTR context, struct ExecBase *SysBase);

/* The console task owns device I/O. Run line editing and echo after the
 * input task has returned from its regular input-handler chain. */
static void NativeConWakeInput(APTR context, struct ExecBase *SysBase)
{
    struct NativeBootCon *state = context;
    if (!state->editor_state && !IsListEmpty(&state->file->conreadmp->mp_MsgList))
        Signal(state->input_worker, BOOT_CON_DEVICE_SIGNAL);
}


/* The device wakes the input task when input arrives in the startup window.
 * Start the normal handler before it consumes that first buffered character. */
static void NativeConWakeFromInput(APTR context, struct ExecBase *SysBase)
{
    struct NativeBootCon *state = context;

    Forbid();
    if (state->watching_input && !state->starting && !state->dispatching && !state->owner_read &&
        (!IsListEmpty(&state->file->conreadmp->mp_MsgList) ||
         (state->watch_window && !IsListEmpty(&state->watch_window->mp_MsgList))))
    {
        if (!NativeConStart(state))
        {
            struct filehandle *fh = state->file;
            if (GetMsg(fh->conreadmp))
            {
                FinishNativeConsoleRead(fh);
                process_input_from_device_task(fh);
                fh->worker_edit = 0;
                startread(fh);
            }
        }
    }
    Permit();
}

static void NativeConWatchInput(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;

    if (!state->watching_input && ConsoleBootConAttach && InputBootConAttach &&
        (fh->flags & FHFLG_CONSOLEDEVICEOPEN))
    {
        state->input_worker = InputBootConAttach(fh->inputbase, NativeConWakeFromInput, state, SysBase);
        if (state->input_worker)
        {
            if (ConsoleBootConAttach(fh->conreadio->io_Device, NativeConWakeInput, state, SysBase))
            {
                state->watching_input = TRUE;
                state->watch_window = fh->window ? fh->window->UserPort : NULL;
                if (state->watch_window)
                {
                    Disable();
                    state->watch_owner = state->watch_window->mp_SigTask;
                    state->watch_signal = state->watch_window->mp_SigBit;
                    state->watch_window->mp_SigTask = state->input_worker;
                    state->watch_window->mp_SigBit = BOOT_CON_DEVICE_SIGBIT;
                    Enable();
                }
            }
            else
                InputBootConAttach(fh->inputbase, NULL, state, SysBase);
        }
    }
    if (state->watching_input)
        startread(fh);
}

static void NativeConStopWatching(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    if (state->watching_input)
    {
        state->watching_input = FALSE;
        if (state->watch_window)
        {
            Disable();
            state->watch_window->mp_SigTask = state->watch_owner;
            state->watch_window->mp_SigBit = state->watch_signal;
            Enable();
            state->watch_window = NULL;
        }
        ConsoleBootConAttach(state->file->conreadio->io_Device, NULL, state, SysBase);
        InputBootConAttach(state->file->inputbase, NULL, state, SysBase);
    }
}

static void NativeConNotifyInput(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    if (state->watching_input)
        NativeConWakeInput(state, SysBase);
}


static BOOL NativeConStartDeviceRead(struct NativeBootCon *state, struct DosPacket *dp, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;
    struct Task *worker;
    struct MsgPort *port = &state->endpoint;

    BOOL read = dp->dp_Type == ACTION_READ && dp->dp_Arg3 > 0;
    BOOL wait = dp->dp_Type == ACTION_WAIT_CHAR && dp->dp_Arg1 > 0;

    if (!read && !wait)
        return FALSE;
    if (state->banner && IntuitionBase->FirstScreen)
        return FALSE;
    if (!state->banner && (!fh->window || !(fh->flags & FHFLG_CONSOLEDEVICEOPEN) ||
                           (!state->owner_read && AvailMem(MEMF_PUBLIC | MEMF_LARGEST) >= 8192)))
        return FALSE;
    NativeConStopWatching(state, SysBase);
    worker = InputBootConAttach(fh->inputbase, NativeConDeviceRead, state, SysBase);
    if (!worker)
    {
        NativeConWatchInput(state, SysBase);
        return FALSE;
    }
    state->input_worker = worker;
    state->editor_replies.mp_Node.ln_Type = NT_MSGPORT;
    state->editor_replies.mp_Flags = PA_SIGNAL;
    state->editor_replies.mp_SigTask = worker;
    state->editor_replies.mp_SigBit = BOOT_CON_DEVICE_SIGBIT;
    NEWLIST(&state->editor_replies.mp_MsgList);
    if (fh->window && !ConsoleBootConAttach(fh->conreadio->io_Device, NativeConWakeInput, state, SysBase))
    {
        InputBootConAttach(fh->inputbase, NULL, state, SysBase);
        NativeConWatchInput(state, SysBase);
        return FALSE;
    }
    state->watching_input = FALSE;
    fh->worker_reply = port;
    Disable();
    if (fh->window && fh->window->UserPort)
    {
        state->editor_window_owner = fh->window->UserPort->mp_SigTask;
        state->editor_window_signal = fh->window->UserPort->mp_SigBit;
        fh->window->UserPort->mp_SigTask = worker;
        fh->window->UserPort->mp_SigBit = BOOT_CON_DEVICE_SIGBIT;
    }
    state->timer_owner = fh->timermp->mp_SigTask;
    state->timer_signal = fh->timermp->mp_SigBit;
    fh->timermp->mp_SigTask = worker;
    fh->timermp->mp_SigBit = BOOT_CON_DEVICE_SIGBIT;
    port->mp_SigTask = worker;
    port->mp_SigBit = BOOT_CON_DEVICE_SIGBIT;
    port->mp_Flags = PA_SIGNAL;
    Enable();
    Signal(worker, BOOT_CON_DEVICE_SIGNAL);
    return TRUE;
}

static void NativeConWorkerPacket(struct NativeBootCon *state, struct DosPacket *dp, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;
    SIPTR result = DOSTRUE;
    LONG error = 0;

    if (NativeConReference(state, dp, &result, &error))
    {
        NativeConReply(state, dp, result, error);
        return;
    }
    switch (dp->dp_Type)
    {
    case ACTION_READ:
        if (dp->dp_Arg3 <= 0)
        {
            NativeConReply(state, dp, dp->dp_Arg3 ? -1 : 0, dp->dp_Arg3 ? ERROR_BAD_NUMBER : 0);
            break;
        }
        fh->breaktask = dp->dp_Port->mp_SigTask;
        con_read(fh, dp);
        if (fh->flags & FHFLG_RAW)
            pump_raw_input(fh);
        break;
    case ACTION_WRITE:
        if (dp->dp_Arg3 <= 0)
        {
            NativeConReply(state, dp, dp->dp_Arg3 ? -1 : 0, dp->dp_Arg3 ? ERROR_BAD_NUMBER : 0);
            break;
        }
        if (!fh->window)
        {
            NativeConReply(state, dp, -1, ERROR_NO_FREE_STORE);
            break;
        }
        fh->breaktask = dp->dp_Port->mp_SigTask;
        do_write(fh, (APTR)dp->dp_Arg2, dp->dp_Arg3);
        result = fh->conwriteio.io_Actual;
        if (fh->conwriteio.io_Error || result == 0)
            NativeConReply(state, dp, -1, ERROR_WRITE_PROTECTED);
        else
            NativeConReply(state, dp, result, 0);
        break;
    case ACTION_WAIT_CHAR:
        if (fh->inputsize > 0)
            NativeConReply(state, dp, DOSTRUE, 0);
        else if (dp->dp_Arg1 <= 0)
            NativeConReply(state, dp, DOSFALSE, 0);
        else if (state->waiting)
            NativeConReply(state, dp, DOSFALSE, ERROR_OBJECT_IN_USE);
        else
        {
            fh->timerreq->tr_node.io_Command = TR_ADDREQUEST;
            fh->timerreq->tr_time.tv_secs = dp->dp_Arg1 / 1000000;
            fh->timerreq->tr_time.tv_micro = dp->dp_Arg1 % 1000000;
            state->waiting = dp;
            SendIO((struct IORequest *)fh->timerreq);
        }
        break;
    case ACTION_CHANGE_SIGNAL:
        result = (IPTR)fh->breaktask;
        if (dp->dp_Arg2)
            fh->breaktask = (struct Task *)dp->dp_Arg2;
        NativeConReply(state, dp, DOSTRUE, result);
        break;
    case ACTION_SCREEN_MODE:
        if (dp->dp_Arg1 && !(fh->flags & FHFLG_RAW))
        {
            fh->flags |= FHFLG_RAW;
            fh->inputstart = fh->inputpos = fh->inputsize;
            HandlePendingReads(fh);
        }
        else if (!dp->dp_Arg1)
            fh->flags &= ~FHFLG_RAW;
        NativeConReply(state, dp, DOSTRUE, 0);
        break;
    case ACTION_INHIBIT:
        NativeConReply(state, dp, DOSTRUE, 0);
        break;
    case ACTION_SEEK:
        NativeConReply(state, dp, DOSTRUE, ERROR_ACTION_NOT_KNOWN);
        break;
    case ACTION_DISK_INFO:
        {
            struct InfoData *info = BADDR(dp->dp_Arg1);
            memset(info, 0, sizeof(*info));
            info->id_DiskType = fh->flags & FHFLG_RAW ? AROS_MAKE_ID('R','A','W',0) : AROS_MAKE_ID('C','O','N',0);
            info->id_VolumeNode = (BPTR)fh->window;
            info->id_InUse = (IPTR)fh->conreadio;
            NativeConReply(state, dp, DOSTRUE, 0);
        }
        break;
    case ACTION_IS_FILESYSTEM:
        NativeConReply(state, dp, DOSFALSE, 0);
        break;
    default:
        /* This includes the last ACTION_END: its stream still has a read
         * or a wait outstanding, which DOS does not allow. */
        NativeConReply(state, dp, DOSFALSE, ERROR_OBJECT_IN_USE);
        break;
    }
}

/* One bounded ConClip request. The input task remains able to process device
 * events while the ConClip process reads the clipboard and replies. */
struct NativeClipRequest
{
    struct Message message;
    struct SGWork *work;
    WORD command;
    struct SGWork sgwork;
    struct StringInfo info;
    UBYTE text[INPUTBUFFER_SIZE + 1];
};

static struct NativeClipRequest *BeginNativePaste(struct MsgPort *replies, struct ExecBase *SysBase)
{
    struct NativeClipRequest *request = AllocVec(sizeof(*request), MEMF_PUBLIC | MEMF_CLEAR | MEMF_NO_EXPUNGE);
    struct MsgPort *clip;
    if (!request)
        return NULL;

    request->message.mn_Node.ln_Type = NT_MESSAGE;
    request->message.mn_ReplyPort = replies;
    request->message.mn_Length = offsetof(struct NativeClipRequest, sgwork);
    request->command = 'V';
    request->work = &request->sgwork;
    request->work->WorkBuffer = request->text;
    request->work->StringInfo = &request->info;
    request->work->Code = 'V';
    request->work->EditOp = EO_BIGCHANGE;
    request->info.MaxChars = sizeof(request->text);

    Forbid();
    clip = FindPort("ConClip.rendezvous");
    if (clip)
        PutMsg(clip, &request->message);
    Permit();
    if (!clip)
    {
        FreeVec(request);
        return NULL;
    }
    return request;
}

static void FinishNativePaste(struct filehandle *fh, struct NativeClipRequest *request)
{
    WORD rest = fh->conbuffersize - fh->conbufferpos;
    WORD room = CONSOLEBUFFER_SIZE - rest;
    size_t length = strnlen(request->text, sizeof(request->text));
    if (length > (size_t)room)
        length = room;
    memmove(fh->consolebuffer + length, fh->consolebuffer + fh->conbufferpos, rest);
    memcpy(fh->consolebuffer, request->text, length);
    fh->conbufferpos = 0;
    fh->conbuffersize = length + rest;
    fh->consolebuffer[fh->conbuffersize] = '\0';
    FreeVec(request);
}


APTR BeginNativeCompletion(struct filehandle *, struct MsgPort *, BOOL);
BOOL FinishNativeCompletion(struct filehandle *, APTR);

/* Interrupts are disabled while the signal destinations change. */
static void NativeConDetach(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;
    struct MsgPort *port = &state->endpoint;

    fh->worker_reply = NULL;
    if (state->editor_window_owner && fh->window && fh->window->UserPort)
    {
        fh->window->UserPort->mp_SigTask = state->editor_window_owner;
        fh->window->UserPort->mp_SigBit = state->editor_window_signal;
        if (!IsListEmpty(&fh->window->UserPort->mp_MsgList))
            Signal(state->editor_window_owner, 1UL << state->editor_window_signal);
    }
    fh->timermp->mp_SigTask = state->timer_owner;
    fh->timermp->mp_SigBit = state->timer_signal;
    port->mp_SigTask = (struct Task *)NativeConPackets;
    port->mp_SigBit = 0;
    port->mp_Flags = PA_CALL;
    if (fh->window)
        ConsoleBootConAttach(fh->conreadio->io_Device, NULL, state, SysBase);
    InputBootConAttach(fh->inputbase, NULL, state, SysBase);
}

/* Leave the original requests queued for RunConsole. Called under
 * Forbid, before the new process can bind the ports. Never migrate
 * an outstanding timer or an unfinished asynchronous edit. */
static BOOL NativeConTransfer(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;

    if (!state->owner_read || state->waiting || state->editor_state ||
        !(fh->flags & FHFLG_READPENDING) || !NativeConStart(state))
        return FALSE;
    startread(fh);
    state->owner_read->transferred = TRUE;
    state->owner_read = NULL;
    Disable();
    NativeConDetach(state, SysBase);
    Enable();
    return TRUE;
}

/* A close can be returned to the owner only while its packet is the
 * sole cooked read. The pending read list holds messages, not packets. */
static BOOL NativeConCanClose(struct NativeBootCon *state)
{
    struct filehandle *fh = state->file;
    struct MinList *reads = &fh->pendingReads;

    return state->owner_read && !state->waiting && !state->editor_state &&
        (fh->flags & (FHFLG_RAW | FHFLG_AUTO | FHFLG_READPENDING)) ==
            (FHFLG_AUTO | FHFLG_READPENDING) &&
        reads->mlh_Head == reads->mlh_TailPred &&
        (struct Message *)reads->mlh_Head == state->owner_read->packet->dp_Link;
}

/* Drain already-received keys after the previous asynchronous edit step. */
static BOOL NativeConEdit(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;

    if (state->editor_state)
    {
        struct Message *reply = GetMsg(&state->editor_replies);
        if (!reply)
            return FALSE;
        if (state->editor_kind == INP_PASTE)
            FinishNativePaste(fh, state->editor_state);
        else if (!FinishNativeCompletion(fh, state->editor_state))
            return FALSE;
        state->editor_state = NULL;
    }
    for (;;)
    {
        BOOL canClose = NativeConCanClose(state);
        if (process_input_from_device_task(fh) && canClose)
            state->close_pending = TRUE;
        if (!fh->worker_edit)
            return TRUE;
        state->editor_kind = fh->worker_edit;
        fh->worker_edit = 0;
        if (state->editor_kind == INP_PASTE)
            state->editor_state = BeginNativePaste(&state->editor_replies, SysBase);
        else
            state->editor_state = BeginNativeCompletion(fh, &state->editor_replies,
                state->editor_kind == INP_SHIFT_TAB);
        if (state->editor_state)
            return FALSE;
    }
}

static BOOL NativeConMenu(struct NativeBootCon *state, struct ExecBase *SysBase)
{
    struct filehandle *fh = state->file;
    struct MsgPort *port = fh->window->UserPort;
    struct IntuiMessage *message;

    if (!port || !fh->winmenu || fh->window->MenuStrip != fh->winmenu)
        return FALSE;
    ForeachNode(&port->mp_MsgList, message)
    {
        struct MenuItem *item;
        if (message->Class != IDCMP_MENUPICK || message->Code == MENUNULL)
            continue;
        item = ItemAddress(fh->winmenu, message->Code);
        IPTR action = item && item->NextSelect == MENUNULL ?
            (IPTR)GTMENUITEM_USERDATA(item) : 0;
        if (action != MEN_CONSOLE_PASTE &&
            (action != MEN_CONSOLE_CLOSE || !NativeConCanClose(state)))
        {
            if (NativeConTransfer(state, SysBase))
                return TRUE;
            continue;
        }
        Disable();
        Remove(&message->ExecMessage.mn_Node);
        Enable();
        ReplyMsg(&message->ExecMessage);
        if (action == MEN_CONSOLE_CLOSE)
        {
            /* Feed the editor the same EOF byte as the close gadget. */
            fh->conbufferpos = 0;
            fh->conbuffersize = 1;
            fh->consolebuffer[0] = 28;
            fh->consolebuffer[1] = 0;
            return !NativeConEdit(state, SysBase);
        }
        state->editor_kind = INP_PASTE;
        state->editor_state = BeginNativePaste(&state->editor_replies, SysBase);
        return state->editor_state != NULL;
    }
    return FALSE;
}

static void NativeConDeviceRead(APTR context, struct ExecBase *SysBase)
{
    struct NativeBootCon *state = context;
    struct MsgPort *port = &state->endpoint;
    struct filehandle *fh = state->file;
    struct Message *message;

    Forbid();
    do
    {
        while ((message = GetMsg(port)) != NULL)
        {
            struct DosPacket *dp = (struct DosPacket *)message->mn_Node.ln_Name;
            if (state->owner_read && dp != state->owner_read->packet &&
                (dp->dp_Type == ACTION_READ || dp->dp_Type == ACTION_WAIT_CHAR ||
                 dp->dp_Type == ACTION_SCREEN_MODE))
            {
                AddHead(&port->mp_MsgList, &message->mn_Node);
                if (NativeConTransfer(state, SysBase))
                {
                    Permit();
                    return;
                }
                Remove(&message->mn_Node);
            }
            NativeConWorkerPacket(state, dp, SysBase);
        }
        if (state->editor_state && !NativeConEdit(state, SysBase))
            break;
        if (!state->close_pending && fh->window && NativeConMenu(state, SysBase))
            break;
        if (state->waiting && GetMsg(fh->timermp))
        {
            NativeConReply(state, state->waiting, DOSFALSE, 0);
            state->waiting = NULL;
        }
        if (!state->close_pending &&
            (fh->window ? GetMsg(fh->conreadmp) != NULL : state->key_bytes != 0))
        {
            if (fh->window)
                FinishNativeConsoleRead(fh);
            else
            {
                CopyMem(state->device_bytes, fh->consolebuffer, state->key_bytes);
                fh->conbufferpos = 0;
                fh->conbuffersize = state->key_bytes;
                fh->consolebuffer[state->key_bytes] = 0;
                state->key_bytes = 0;
            }
            if (state->waiting)
            {
                AbortIO((struct IORequest *)fh->timerreq);
                WaitIO((struct IORequest *)fh->timerreq);
                NativeConReply(state, state->waiting, DOSTRUE, 0);
                state->waiting = NULL;
            }
            if (fh->flags & FHFLG_RAW)
                pump_raw_input(fh);
            else if (!NativeConEdit(state, SysBase))
                break;
        }
        if ((fh->flags & FHFLG_READPENDING) || state->waiting)
        {
            if (fh->window)
                startread(fh);
            break;
        }

        /* Maintain the published endpoint when returning to the original
         * owner. A packet inserted under interrupt is either processed by
         * this worker or sees the restored callback. */
        Disable();
        if (state->close_pending || IsListEmpty(&port->mp_MsgList))
        {
            NativeConDetach(state, SysBase);
            Enable();
            break;
        }
        Enable();
    } while (TRUE);
    Permit();
}
