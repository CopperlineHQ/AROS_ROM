/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Display an alert in supervisor mode.
*/

#include <aros/debug.h>
#include <exec/execbase.h>

#include "etask.h"
#include "exec_intern.h"
#include "exec_util.h"

#ifdef EXEC_STREAM_ALERTS
#include <alert_stream.h>
#endif

void Alert_DisplayKrnAlert(struct Task * task, ULONG alertNum, APTR location, APTR stack, UBYTE type, APTR data,
        struct ExecBase *SysBase)
{
    char *buffer = PrivExecBase(SysBase)->AlertBuffer;
#ifdef EXEC_STREAM_ALERTS
    struct AlertStream stream = { AlertBufferOutput(buffer, SYSTEM_ALERT_SIZE), SysBase, alertNum };
    struct AlertOutput *out = &stream.out;
    out->overflow = StreamAlert;
#else
    struct AlertOutput buf = AlertBufferOutput(buffer, SYSTEM_ALERT_SIZE);
    struct AlertOutput *out = &buf;
#endif

    AlertWrite(out, Alert_GetTitle(alertNum));
    AlertWrite(out, "\n");
    FormatAlert(out, alertNum, task, location, type, SysBase);
    FormatAlertExtra(out, stack, type, data, SysBase);

#ifdef EXEC_STREAM_ALERTS
    FinishAlertStream(&stream);
#else
    KrnDisplayAlert(alertNum, buffer);
#endif
}

/*
 * Display an alert via kernel.resource. This is called in a critical, hardly recoverable condition.
 * Interrupts and multitasking are disabled here.
 *
 * Note that we use shared buffer in SysBase for alert text.
 */
void Exec_SystemAlert(ULONG alertNum, APTR location, APTR stack, UBYTE type, APTR data, struct ExecBase *SysBase)
{
    D(bug("[SystemAlert] Code 0x%08X, type %d, data 0x%p\n", alertNum, type, data));

    if ((GET_THIS_TASK == PrivExecBase(SysBase)->SAT.sat_Task) &&
            (PrivExecBase(SysBase)->SAT.sat_Params[1] != (IPTR) NULL))
    {
        /* SupervisorAlertTask crashed when trying to show crash information for another task (double fault) */

        struct Task * t = (struct Task*)PrivExecBase(SysBase)->SAT.sat_Params[1];
        ULONG alertNum = PrivExecBase(SysBase)->SAT.sat_Params[0];
        if (t)
        {
            struct IntETask * iet = GetIntETask(t);
            location = iet->iet_AlertLocation;
            stack = iet->iet_AlertStack;
            type = iet->iet_AlertType;
            data = (APTR)ETaskAlertData(iet);
        }
        else
            t = PrivExecBase(SysBase)->SAT.sat_Task;

        Alert_DisplayKrnAlert(t, alertNum | AT_DeadEnd, location, stack, type, data, SysBase);
    }
    else if (PrivExecBase(SysBase)->SAT.sat_IsAvailable && !(alertNum & AT_DeadEnd))
    {
        /* SupervisorAlertTask is available, use it */

        PrivExecBase(SysBase)->SAT.sat_Params[0] = alertNum;
        PrivExecBase(SysBase)->SAT.sat_Params[1] = (IPTR)GET_THIS_TASK;

        Signal(PrivExecBase(SysBase)->SAT.sat_Task, SIGF_SINGLE);
    }
    else
    {
        Alert_DisplayKrnAlert(GET_THIS_TASK, alertNum, location, stack, type, data, SysBase);
    }
}
