/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* PA_CALL runs synchronously, with the port in D0 and ExecBase in A6.
 * ReplyMsg may itself dispatch straight back into the sender. */
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <proto/dos.h>
#include <proto/exec.h>

static struct MsgPort request, response;
static struct Message msg;
static struct ExecBase *expectedBase;
static unsigned step, failures;
static IPTR start, depth;

AROS_INTH1(softReceive, struct MsgPort *, port)
{
    AROS_INTFUNC_INIT
    struct Message *m = GetMsg(port);
    if (m)
        ReplyMsg(m);
    return 0;
    AROS_INTFUNC_EXIT
}

AROS_UFH2(static void, receive,
    AROS_UFHA(struct MsgPort *, port, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT

    if (SysBase != expectedBase || port != (step ? &response : &request) ||
        GetMsg(port) != &msg || !IsListEmpty(&port->mp_MsgList))
    {
        ++failures;
        return;
    }
    if (port == &request)
    {
        if (msg.mn_Node.ln_Type != NT_MESSAGE)
            ++failures;
        ++step;
        ReplyMsg(&msg);
        if (step != 2)
            ++failures;
    }
    else
    {
        depth = start - (IPTR)AROS_GET_SP;
        if (step != 1 || msg.mn_Node.ln_Type != NT_REPLYMSG)
            ++failures;
        ++step;
    }
    AROS_USERFUNC_EXIT
}

int main(void)
{
    struct MsgPort *signals = CreateMsgPort();
    struct Interrupt intr = {0};
    ULONG mask;

    if (!signals)
        return 20;
    expectedBase = SysBase;
    request.mp_Node.ln_Type = response.mp_Node.ln_Type = NT_MSGPORT;
    request.mp_Flags = response.mp_Flags = PA_CALL;
    request.mp_SigTask = response.mp_SigTask = (struct Task *)receive;
    NewList(&request.mp_MsgList);
    NewList(&response.mp_MsgList);
    msg.mn_ReplyPort = &response;
    start = (IPTR)AROS_GET_SP;
    PutMsg(&request, &msg);
    if (step != 2)
        ++failures;

    /* With PA_IGNORE the message must still be linked, but the callback
     * must not run. Use an ordinary signalling port for the reply. */
    request.mp_Flags = PA_IGNORE;
    msg.mn_ReplyPort = signals;
    mask = 1UL << signals->mp_SigBit;
    SetSignal(0, mask);
    PutMsg(&request, &msg);
    if (step != 2 || GetMsg(&request) != &msg || msg.mn_Node.ln_Type != NT_MESSAGE)
        ++failures;
    else
    {
        ReplyMsg(&msg);
        if (!(SetSignal(0, mask) & mask))
            ++failures;
        if (GetMsg(signals) != &msg ||
            msg.mn_Node.ln_Type != NT_REPLYMSG)
            ++failures;
    }
    if (!failures)
    {
        intr.is_Node.ln_Type = NT_INTERRUPT;
        intr.is_Code = (APTR)softReceive;
        intr.is_Data = &request;
        request.mp_Flags = PA_SOFTINT;
        request.mp_SoftInt = &intr;
        PutMsg(&request, &msg);
        WaitPort(signals);
        if (GetMsg(signals) != &msg || msg.mn_Node.ln_Type != NT_REPLYMSG)
            ++failures;
    }
    DeleteMsgPort(signals);

    bug("PORT STACK: %lu bytes, %lu delivery failures\n", (ULONG)depth, (ULONG)failures);
    return failures || depth > 112 ? 20 : 0;
}
