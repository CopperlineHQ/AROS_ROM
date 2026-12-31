/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run the 68k register formatter without a SegTracker installed. The
 * debugger supplies no destination, the requester supplies a bounded one. */
typedef void (*VOID_FUNC)(void);
typedef void *RAWARG;
struct ExceptionContext { ULONG pc; };
#define AROS_UFH2(ret, name, a, b) ret name(a, b)
#define AROS_UFHA(type, arg, reg) type arg
#define AROS_USERFUNC_INIT
#define AROS_USERFUNC_EXIT
#define AROS_UFC3(...) NULL
#define FindSemaphore(name) NULL
#define Forbid()
#define Permit()
#define NewRawDoFmt(...) NULL
#define RAWFMTFUNC_STRING ((VOID_FUNC)0)
#define RAWFMTFUNC_SERIAL ((VOID_FUNC)1)

static int serial;
static void RawDoFmt(const char *fmt, RAWARG regs, VOID_FUNC put, APTR data)
{
    assert(strstr(fmt, "D0:") && strstr(fmt, "PC:"));
    if (put == RAWFMTFUNC_SERIAL)
        serial++;
    else
    {
        void (*emit)(UBYTE, struct AlertOutput *) = (void (*)(UBYTE, struct AlertOutput *))put;
        emit('D', data);
        emit('0', data);
        emit(0, data);
    }
}
