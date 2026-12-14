/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

struct Task *InputBootConAttach(struct Device *device, void (*pump)(APTR, struct ExecBase *),
    APTR context, struct ExecBase *SysBase)
{
    struct inputbase *base = (struct inputbase *)device;
    struct Task *task = NULL;
    Forbid();
    if (!base->BootConsoleState || base->BootConsoleState == context)
    {
        base->BootConsolePump = pump;
        base->BootConsoleState = pump ? context : NULL;
        task = base->InputTask;
    }
    Permit();
    return task;
}
