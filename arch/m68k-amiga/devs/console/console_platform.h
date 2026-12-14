/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include "resident_policy.h"

static inline BOOL DeferConsoleTask(struct ExecBase *SysBase)
{
    return OpenResource(DEFERRED_RESIDENT_RESOURCE) != NULL;
}
