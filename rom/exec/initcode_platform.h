/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef EXEC_INITCODE_PLATFORM_H
#define EXEC_INITCODE_PLATFORM_H

#include "resident_policy.h"

static inline const struct DeferredResidentPolicy *PrepareResidentPolicy(struct ExecBase *SysBase)
{
    return NULL;
}

#endif
