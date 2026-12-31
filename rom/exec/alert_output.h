/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef EXEC_ALERT_OUTPUT_H
#define EXEC_ALERT_OUTPUT_H

/* next always points at the terminator. A requester has a fixed limit.
 * A kernel console can drain a full buffer without allocating memory. */
struct AlertOutput
{
    char *next;
    char *limit;
    void (*overflow)(struct AlertOutput *, UBYTE);
};

static inline struct AlertOutput AlertBufferOutput(char *text, ULONG size)
{
    *text = 0;
    return (struct AlertOutput){ text, text + size - 1, NULL };
}

APTR AlertPutCh(APTR data, UBYTE ch);
void AlertWrite(struct AlertOutput *out, CONST_STRPTR text);

#define AlertPrintf(out, fmt, ...) \
    NewRawDoFmt(fmt, (VOID_FUNC)AlertPutCh, out, __VA_ARGS__)

#endif
