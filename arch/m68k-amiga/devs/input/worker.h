/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/asmcall.h>
#include <resources/task.h>
#include <proto/task.h>

/* The game may remove the worker while keeping input.device open.
 * Exec frees the task, stack and command port together. Detach the
 * device before that happens, while the port can still be drained. */
static AROS_UFH3(IPTR, WorkerNotify,
    AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(struct Task *, task, A2),
    AROS_UFHA(struct TaskNotifyMsg *, msg, A1))
{
    AROS_USERFUNC_INIT
    struct inputbase *base = hook->h_Data;

    if (msg->tnm_Action == TNA_REMOVED && task == base->InputTask)
    {
        struct MsgPort *port = base->CommandPort;
        struct IORequest *io;

        Forbid();
        Disable();
        base->CommandPort = NULL;
        base->ResetSig = 0;
        base->InputTask = NULL;
        /* The outstanding keyboard, mouse and timer reads can still
         * complete. Their reply ports must not signal a freed task. */
        for (unsigned i = 0; i < 4; i++)
        {
            struct MsgPort *reply = base->WorkerPorts[i];
            if (reply)
            {
                reply->mp_Flags = PA_IGNORE;
                reply->mp_SigTask = NULL;
            }
        }
        Enable();
        while ((io = (struct IORequest *)GetMsg(port)))
        {
            io->io_Error = IOERR_ABORTED;
            ReplyMsg(&io->io_Message);
        }
        Permit();
    }
    return 0;
    AROS_USERFUNC_EXIT
}

/* The resident device outlives its worker. Match by identity because
 * names can be shared and Exec can reuse the task's memory. */
static void WatchInputWorker(struct inputbase *base)
{
    APTR TaskResBase = OpenResource("task.resource");

    base->WorkerHook.h_Entry = (HOOKFUNC)WorkerNotify;
    base->WorkerHook.h_Data = base;
    if (TaskResBase)
        AddTaskNotifyHook(&base->WorkerHook);
}

/* The port belongs to the task. Keep removal from freeing it between
 * the availability check and PutMsg, including for interrupt callers. */
static BOOL QueueInputCommand(struct inputbase *base, struct IOStdReq *io)
{
    struct MsgPort *port;

    Disable();
    port = base->CommandPort;
    if (port)
    {
        io->io_Flags &= ~IOF_QUICK;
        PutMsg(port, &io->io_Message);
    }
    Enable();
    return port != NULL;
}

/* Private ROM link, like InputBootConAttach. */
BOOL InputWorkerGone(struct Device *device)
{
    struct inputbase *base = (struct inputbase *)device;
    return device && device->dd_Library.lib_PosSize >= sizeof(*base) &&
        base->WorkerHook.h_Entry == (HOOKFUNC)WorkerNotify && !base->CommandPort;
}
