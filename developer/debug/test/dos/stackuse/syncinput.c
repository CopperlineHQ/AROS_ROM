/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A high priority synchronous child may finish immediately. Its shared
 * interactive input must be transferred before it runs and restored after
 * it exits. Run from a disposable test boot. */
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>

static volatile BOOL ran, early;
static volatile ULONG transitions;
static IPTR owner;

AROS_UFH2(static void, input_packets,
    AROS_UFHA(struct MsgPort *, port, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT
    struct Message *message;
    while ((message = GetMsg(port)))
    {
        struct DosPacket *packet = (struct DosPacket *)message->mn_Node.ln_Name;
        IPTR previous = owner;
        if (packet->dp_Type == ACTION_CHANGE_SIGNAL)
        {
            if (!transitions && ran)
                early = TRUE;
            owner = packet->dp_Arg2;
            ++transitions;
            ReplyPkt(packet, DOSTRUE, previous);
        }
        else
            ReplyPkt(packet, DOSFALSE, ERROR_ACTION_NOT_KNOWN);
    }
    AROS_USERFUNC_EXIT
}

static LONG child(void)
{
    ran = TRUE;
    return RETURN_OK;
}

int main(void)
{
    struct MsgPort port = {0};
    struct FileHandle *fh = AllocDosObject(DOS_FILEHANDLE, NULL);
    struct Task *task = FindTask(NULL);
    ULONG i, failures = 0;
    const IPTR initial = (IPTR)&((struct Process *)task)->pr_MsgPort;

    if (!fh)
        return RETURN_FAIL;
    port.mp_Node.ln_Type = NT_MSGPORT;
    port.mp_Flags = PA_CALL;
    port.mp_SigTask = (struct Task *)input_packets;
    NEWLIST(&port.mp_MsgList);
    fh->fh_Type = &port;
    fh->fh_Interactive = DOSTRUE;
    for (i = 0; i < 32; ++i)
    {
        ran = early = FALSE;
        transitions = 0;
        owner = initial;
        BOOL created = CreateNewProcTags(NP_Entry, (IPTR)child,
            NP_Priority, 50, NP_Synchronous, TRUE,
            NP_Input, MKBADDR(fh), NP_CloseInput, FALSE, TAG_DONE) != NULL;
        if (!created || !ran || early || transitions != 2 || owner != initial)
        {
            bug("SYNC INPUT FAIL: iteration %lu, ran %ld, early %ld, transfers %lu, restored %ld\n",
                i, (LONG)ran, (LONG)early, transitions, (LONG)(owner == initial));
            ++failures;
            break;
        }
    }
    FreeDosObject(DOS_FILEHANDLE, fh);
    bug("SYNC INPUT TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
