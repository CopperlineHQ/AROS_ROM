/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef INPUT_PLATFORM_H
#define INPUT_PLATFORM_H

enum InputBackendResult
{
    INPUT_BACKEND_HIDD, INPUT_BACKEND_READY, INPUT_BACKEND_FAILED
};

static inline BOOL HasPlatformInput(struct ExecBase *SysBase)
{
    return FALSE;
}

static inline enum InputBackendResult OpenPlatformInput(BOOL mouse,
    void (*event)(APTR, APTR), APTR context, struct ExecBase *SysBase)
{
    return INPUT_BACKEND_HIDD;
}

#endif
