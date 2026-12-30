/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* WB 1.3 NEWCON builds IO requests on a reused BCPL stack. Exercise the
 * real setIO and taskwait entries with nonzero bytes in the message. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <exec/io.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static BPTR invoke(ULONG index, BPTR request, ULONG command)
{
    ULONG scratch[64] = {0}, frame[5] = {0};
    register BPTR result __asm("d1") = request;
    register ULONG op __asm("d2") = command;
    register APTR globals __asm("a2") = scratch + 64;
    register APTR entry __asm("a4") = ((APTR *)DOSBase->dl_GV)[index];
    register APTR args __asm("a1") = frame;

    __asm volatile(
        "move.l %%a6,%%sp@-\n\t"
        "lea 1f(%%pc),%%a6\n\t"
        "suba.l %%a0,%%a0\n\t"
        "moveq #0,%%d3\n\t"
        "moveq #0,%%d4\n\t"
        "jmp %%a4@\n"
        "1: move.l %%sp@+,%%a6"
        : "+d"(result), "+d"(op), "+a"(args)
        : "a"(globals), "a"(entry)
        : "d0", "d3", "d4", "a0", "cc", "memory");
    return result;
}

int main(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct IOStdReq io __attribute__((aligned(4)));
    ULONG command, failures = 0;

    for (command = CMD_READ; command <= CMD_WRITE; ++command)
    {
        memset(&io, 0xa5, sizeof(io));
        io.io_Message.mn_ReplyPort = &me->pr_MsgPort;
        invoke(0x18 / 4, MKBADDR(&io), command);
        PutMsg(&me->pr_MsgPort, &io.io_Message);
        BPTR packet = invoke(0xa4 / 4, 0, 0);
        if (BADDR(packet) != &io.io_Unit || io.io_Command != command ||
            io.io_Actual != (command == CMD_READ ? 1001 : 1002))
            ++failures;
    }
    bug("BCPL IO TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
