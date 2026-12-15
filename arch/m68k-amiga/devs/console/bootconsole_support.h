/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

struct Task *ConsoleBootConAttach(struct Device *device, void (*pump)(APTR, struct ExecBase *),
    APTR context, struct ExecBase *SysBase)
{
    struct ConsoleBase *base = (struct ConsoleBase *)device;
    struct Task *task = NULL;
    Forbid();
    if (!base->cb_BootReadData || base->cb_BootReadData == context)
    {
        base->cb_BootRead = pump;
        base->cb_BootReadData = pump ? context : NULL;
        task = base->consoleTask;
    }
    Permit();
    return task;
}
