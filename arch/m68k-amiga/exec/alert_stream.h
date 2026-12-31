/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef EXEC_ALERT_STREAM_H
#define EXEC_ALERT_STREAM_H

#include <alert_frame.h>

/* Keep the normal KrnDisplayAlert call for short reports. Longer ones
 * always have a complete frame header before the first spill. */
_Static_assert(SYSTEM_ALERT_SIZE > (ALERT_WIDTH - 1) * ALERT_HEADER_LINES,
               "alert buffer must fit the centered header");

struct AlertStream
{
    struct AlertOutput out;
    struct ExecBase *sys;
    ULONG code;
};

static void StreamBody(struct AlertOutput *out, UBYTE ch)
{
    struct ExecBase *SysBase = ((struct AlertStream *)out)->sys;
    KrnPutChar(ch);
}

static void StreamAlert(struct AlertOutput *out, UBYTE ch)
{
    struct AlertStream *stream = (struct AlertStream *)out;
    struct ExecBase *SysBase = stream->sys;
    char *text = PrivExecBase(SysBase)->AlertBuffer;
    char *body = text;

    /* Split where the kernel would start printing uncentered text. */
    for (unsigned int i = 0; i < ALERT_HEADER_LINES; i++)
        body += AlertLineLength(body) + 1;
    body[-1] = 0;
    KrnDisplayAlert(stream->code, text);
    while (*body)
        KrnPutChar(*body++);
    out->overflow = StreamBody;
    KrnPutChar(ch);
}

static inline void FinishAlertStream(struct AlertStream *stream)
{
    struct ExecBase *SysBase = stream->sys;
    if (stream->out.overflow != StreamBody)
    {
        KrnDisplayAlert(stream->code, PrivExecBase(SysBase)->AlertBuffer);
        return;
    }

    KrnPutChar('\n');
    for (unsigned int i = 0; i < ALERT_WIDTH; i++)
        KrnPutChar('#');
    KrnPutChar('\n');
}
#endif
