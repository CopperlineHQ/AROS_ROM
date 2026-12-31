/*
    Copyright (C) 2010-2026, The AROS Development Team. All rights reserved.

    Desc: CPU context parsing routines.
*/

#include <exec/rawfmt.h>

#include "exec_intern.h"
#include "exec_util.h"

AROS_UFP3(UBYTE*, SegTrack,
    AROS_UFPA(ULONG, Address, A0),
    AROS_UFPA(ULONG*, SegNum, A1),
    AROS_UFPA(ULONG*, Offset, A2));

struct SegSem
{
    struct SignalSemaphore seg_Semaphore;
    APTR seg_Find;
};
#define SEG_SEM "SegTracker"

/* RawDoFmt uses the register callback ABI, VNewRawDoFmt uses C. */
static AROS_UFH2(void, PutRegister,
    AROS_UFHA(UBYTE, ch, D0),
    AROS_UFHA(struct AlertOutput *, out, A3))
{
    AROS_USERFUNC_INIT
    AlertPutCh(out, ch);
    AROS_USERFUNC_EXIT
}

void FormatCPUContext(struct AlertOutput *out, struct ExceptionContext *ctx, struct ExecBase *SysBase)
{
    struct SegSem *segSem;
    VOID_FUNC dest = out ? (VOID_FUNC)PutRegister : RAWFMTFUNC_SERIAL;

    RawDoFmt("D0: %08lx %08lx %08lx %08lx\n"
                   "D4: %08lx %08lx %08lx %08lx\n"
                   "A0: %08lx %08lx %08lx %08lx\n"
                   "A4: %08lx %08lx %08lx %08lx\n"
                   "SR:     %04x\n"
                   "PC: %08lx\n", (RAWARG)ctx, dest, out);

    segSem = (struct SegSem *)FindSemaphore(SEG_SEM);
    if (segSem) {
        ULONG SegNum, SegOffset, SegList;
        Forbid();
        UBYTE *name = AROS_UFC3(UBYTE*, segSem->seg_Find,
            AROS_UFCA(ULONG, ctx->pc, A0),
            AROS_UFCA(ULONG*, &SegNum, A1),
            AROS_UFCA(ULONG*, &SegOffset, A2));
        if (name) {
            AROS_UFC3(UBYTE*, segSem->seg_Find,
               AROS_UFCA(ULONG, ctx->pc, A0),
               AROS_UFCA(ULONG*, &SegList, A1),
               AROS_UFCA(ULONG*, &SegList, A2));
            NewRawDoFmt("SegTracker: %s\nHunk %ld, Offset $%08lx, SegList $%08lx\n",
                out ? (VOID_FUNC)AlertPutCh : RAWFMTFUNC_SERIAL, out, name, SegNum, SegOffset, SegList);
        }
        Permit();
    }
}

/* Unwind a single stack frame */
APTR UnwindFrame(APTR fp, APTR *caller)
{
    return NULL;
}
