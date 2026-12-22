/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <defines/exec_LVO.h>
#include <exec/io.h>
#include <proto/dos.h>
#include <proto/exec.h>

/* Super Street Fighter II Turbo keeps the unpack cursor in A1 and the
 * buffer base in A5 across CacheClearU(). Call the vector directly so
 * the compiler cannot reload the cursor after the call. */
static unsigned check_cache_clear(void)
{
    UBYTE buffer[32];
    register APTR base __asm("a0") = buffer;
    register APTR cursor __asm("a1") = buffer + 16;
    register struct ExecBase *exec __asm("a6") = SysBase;
    unsigned failures;

    __asm volatile(
        "move.l %%a5,-(%%sp)\n\t"
        "move.l %0,%%a5\n\t"
        "jsr %2@(%c3)\n\t"
        "move.l %%a5,%0\n\t"
        "move.l (%%sp)+,%%a5"
        : "+r"(base), "+r"(cursor)
        : "r"(exec), "i"(-LVOCacheClearU * LIB_VECTSIZE)
        : "d0", "d1", "cc", "memory");

    failures = (cursor != buffer + 16) + (base != buffer);
    bug("CacheClearU: A1 %p expected %p, A5 %p expected %p\n",
        cursor, buffer + 16, base, buffer);
    return failures;
}

/* The game passes A0 straight to CreateIORequest and A1 straight to
 * OpenDevice. Check each result independently, using only the documented
 * D0 results for subsequent calls and cleanup. */
static unsigned check_io_registers(void)
{
    register struct ExecBase *exec __asm("a6") = SysBase;
    register IPTR result __asm("d0");
    register APTR a0 __asm("a0");
    register APTR a1 __asm("a1");
    struct MsgPort *port;
    struct IORequest *request;
    unsigned failures;

    __asm volatile("jsr %2@(%c3)"
        : "=r"(result), "=r"(a0)
        : "r"(exec), "i"(-LVOCreateMsgPort * LIB_VECTSIZE)
        : "d1", "a1", "cc", "memory");
    port = (struct MsgPort *)result;
    if (!port)
        return 1;
    failures = (a0 != port);

    a0 = port;
    result = sizeof(struct IOStdReq);
    __asm volatile("jsr %3@(%c4)"
        : "+r"(result), "+r"(a0), "=r"(a1)
        : "r"(exec), "i"(-LVOCreateIORequest * LIB_VECTSIZE)
        : "d1", "cc", "memory");
    request = (struct IORequest *)result;
    failures += (!request || a1 != request);
    if (request)
    {
        failures += (request->io_Message.mn_ReplyPort != port);
        DeleteIORequest(request);
    }
    DeleteMsgPort(port);
    return failures;
}

int main(void)
{
    unsigned cache = check_cache_clear();
    unsigned io = check_io_registers();

    bug("EXEC REGISTERS: cache %u, I/O %u, %u failures\n",
        cache, io, cache + io);
    return (cache || io) ? RETURN_FAIL : RETURN_OK;
}
