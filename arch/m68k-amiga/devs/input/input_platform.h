/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef INPUT_PLATFORM_H
#define INPUT_PLATFORM_H

#include "amigainput.h"
#include "resident_policy.h"

enum InputBackendResult
{
    INPUT_BACKEND_HIDD, INPUT_BACKEND_READY, INPUT_BACKEND_FAILED
};

static inline BOOL HasPlatformInput(struct ExecBase *SysBase)
{
    return OpenResource(DEFERRED_RESIDENT_RESOURCE) != NULL;
}

static inline enum InputBackendResult OpenPlatformInput(BOOL mouse,
    void (*event)(APTR, APTR), APTR context, struct ExecBase *SysBase)
{
    struct AmigaInput *input;
    enum AmigaInputChannel channel = mouse ? AMIGA_INPUT_MOUSE : AMIGA_INPUT_KEYBOARD;

    if (!HasPlatformInput(SysBase))
        return INPUT_BACKEND_HIDD;

    input = OpenResource(AMIGA_INPUT_RESOURCE);
    if (input && input->listen(input, channel, event, context, SysBase))
        return INPUT_BACKEND_READY;
    return INPUT_BACKEND_FAILED;
}

#endif
