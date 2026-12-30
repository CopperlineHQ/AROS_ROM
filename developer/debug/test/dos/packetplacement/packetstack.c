/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Observe the stack where an ordinary synchronous handler receives the
 * packet, before its own DOS and Exec calls. No window or hardware needed. */
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>

static struct MsgPort endpoint;
static struct FileHandle file __attribute__((aligned(4)));
static struct DosPacket received;
static struct MsgPort *reply;
static IPTR handlerSP;
static ULONG calls;
static BOOL links;

AROS_UFH2(static void, receive,
    AROS_UFHA(struct MsgPort *, port, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT
    struct Message *msg;
    struct DosPacket *dp;

    handlerSP = (IPTR)AROS_GET_SP;
    msg = GetMsg(port);
    dp = (struct DosPacket *)msg->mn_Node.ln_Name;
    received = *dp;
    links = port == &endpoint && dp->dp_Link == msg &&
            msg->mn_Node.ln_Type == NT_MESSAGE &&
            dp->dp_Port == reply && msg->mn_ReplyPort == reply;
    ++calls;
    ReplyPkt(dp, dp->dp_Type == ACTION_WRITE ? dp->dp_Arg3 : 42, ERROR_SEEK_ERROR);
    AROS_USERFUNC_EXIT
}

int main(void)
{
    static const char text[] = "packet";
    struct Process *self = (struct Process *)FindTask(NULL);
    struct DosPacket *dp;
    IPTR before, used;
    LONG result;
    BOOL ok;

    endpoint.mp_Node.ln_Type = NT_MSGPORT;
    endpoint.mp_Flags = PA_CALL;
    endpoint.mp_SigTask = (struct Task *)receive;
    NewList(&endpoint.mp_MsgList);
    file.fh_Type = &endpoint;
    file.fh_Arg1 = 123;
    reply = &self->pr_MsgPort;

    before = (IPTR)AROS_GET_SP;
    result = Write(MKBADDR(&file), (APTR)text, sizeof(text) - 1);
    used = before - handlerSP;
    ok = result == sizeof(text) - 1 && IoErr() == ERROR_SEEK_ERROR &&
         calls == 1 && links && received.dp_Type == ACTION_WRITE &&
         received.dp_Arg1 == 123 && received.dp_Arg2 == (IPTR)text &&
         received.dp_Arg3 == sizeof(text) - 1 && !received.dp_Arg4 &&
         !received.dp_Arg5 && !received.dp_Arg6 && !received.dp_Arg7;

    result = DoPkt(&endpoint, ACTION_SEEK, 1, -2, 3, -4, 5);
    ok &= result == 42 && IoErr() == ERROR_SEEK_ERROR && calls == 2 && links &&
          received.dp_Type == ACTION_SEEK && received.dp_Arg1 == 1 &&
          received.dp_Arg2 == -2 && received.dp_Arg3 == 3 &&
          received.dp_Arg4 == -4 && received.dp_Arg5 == 5 &&
          !received.dp_Arg6 && !received.dp_Arg7;

    /* A short packet after the five-argument call must not retain data. */
    result = WaitForChar(MKBADDR(&file), 9876);
    ok &= result && IoErr() == ERROR_SEEK_ERROR && calls == 3 && links &&
          received.dp_Type == ACTION_WAIT_CHAR && received.dp_Arg1 == 9876 &&
          !received.dp_Arg2 && !received.dp_Arg3 && !received.dp_Arg4 &&
          !received.dp_Arg5 && !received.dp_Arg6 && !received.dp_Arg7;

    /* SendPkt must keep the caller's packet, including the last two
     * arguments, and use the explicitly supplied reply port. */
    dp = AllocDosObject(DOS_STDPKT, NULL);
    reply = CreateMsgPort();
    if (dp && reply)
    {
        dp->dp_Type = ACTION_SEEK;
        dp->dp_Arg6 = 6;
        dp->dp_Arg7 = -7;
        SendPkt(dp, &endpoint, reply);
        ok &= GetMsg(reply) == dp->dp_Link && calls == 4 && links &&
              received.dp_Arg6 == 6 && received.dp_Arg7 == -7 &&
              dp->dp_Res1 == 42 && dp->dp_Res2 == ERROR_SEEK_ERROR;
    }
    else
        ok = FALSE;
    if (reply)
        DeleteMsgPort(reply);
    if (dp)
        FreeDosObject(DOS_STDPKT, dp);

    bug("PACKET STACK: %lu bytes, delivery %s\n", (ULONG)used, ok ? "pass" : "fail");
    return ok && used <= 192 ? RETURN_OK : RETURN_FAIL;
}
