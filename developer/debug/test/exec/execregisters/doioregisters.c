/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run with a disk in DF0. Dune reads io_Actual through A1 immediately
 * after DoIO(TD_CHANGENUM), then reuses A1 for TD_CHANGESTATE. */
#include <aros/debug.h>
#include <defines/exec_LVO.h>
#include <devices/trackdisk.h>
#include <dos/dos.h>
#include <exec/errors.h>
#include <exec/io.h>
#include <proto/exec.h>

static unsigned check_doio(struct IOStdReq *io, UWORD command, LONG expected)
{
    register struct ExecBase *exec __asm("a6") = SysBase;
    register struct IOStdReq *request __asm("a1") = io;
    register LONG result __asm("d0");

    io->io_Command = command;
    io->io_Actual = ~0UL;
    __asm volatile("jsr %2@(%c3)"
        : "=r"(result), "+r"(request)
        : "r"(exec), "i"(-LVODoIO * LIB_VECTSIZE)
        : "d1", "a0", "cc", "memory");

    /* Check both scratch registers before logging or calling GetMsg.
     * Only dereference the original request, even on a failing ROM. */
    BOOL failed = request != io || result != expected || io->io_Error != expected;
    bug("DoIO command %u: A1 %p expected %p, D0 %ld, flags %lu\n",
        (unsigned)command, request, io, result, (ULONG)io->io_Flags);
    return GetMsg(io->io_Message.mn_ReplyPort) != NULL || failed;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IORequest *req = port ? CreateIORequest(port, sizeof(struct IOExtTD)) : NULL;
    struct IOStdReq *io = (struct IOStdReq *)req;
    unsigned failures = 1;

    if (req && OpenDevice("trackdisk.device", 0, req, 0) == 0)
    {
        failures = check_doio(io, TD_CHANGENUM, 0);
        ULONG changes = io->io_Actual;
        if (!(io->io_Flags & IOF_QUICK) || changes == ~0UL)
            ++failures;
        failures += check_doio(io, TD_CHANGESTATE, 0);
        if ((io->io_Flags & IOF_QUICK) || io->io_Actual != 0)
            ++failures;
        failures += check_doio(io, CMD_INVALID, IOERR_NOCMD);

        /* SendIO must still queue the request, even for the quick query. */
        io->io_Command = TD_CHANGENUM;
        io->io_Actual = ~0UL;
        SendIO(req);
        if (WaitIO(req) || (io->io_Flags & IOF_QUICK) ||
            io->io_Actual != changes || GetMsg(port))
            ++failures;
        CloseDevice(req);
    }
    if (req)
        DeleteIORequest(req);
    if (port)
        DeleteMsgPort(port);
    bug("DoIO REGISTERS TEST: %u failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
