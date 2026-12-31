/*
    Copyright (C) 2010-2026, The AROS Development Team. All rights reserved.

    Desc: CPU context parsing routines. Dummy nonfunctional template.
          See code in arch/i386-all/exec/alert_cpu.c for working example.
*/

#include "exec_intern.h"
#include "exec_util.h"

void FormatCPUContext(struct AlertOutput *out, struct ExceptionContext *ctx,
    struct ExecBase *SysBase)
{
    if (out)
        AlertWrite(out, "Not implemented");
}

/* Unwind a single stack frame */
APTR UnwindFrame(APTR fp, APTR *caller)
{
    return NULL;
}
