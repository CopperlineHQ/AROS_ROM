/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGA_QUICKREPEAT_H
#define AMIGA_QUICKREPEAT_H

#include <proto/exec.h>

/* BeginIO and the task arming the timer can now access a setting
 * concurrently. Keep the seconds and microseconds together, including for interrupt
 * callers. Never hold interrupts disabled across SendIO or ReplyMsg. */
static inline void CopyRepeatTime(struct timeval *to, const struct timeval *from)
{
    Disable();
    *to = *from;
    Enable();
}

#endif
