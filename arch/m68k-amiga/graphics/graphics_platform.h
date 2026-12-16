/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GRAPHICS_PLATFORM_H
#define GRAPHICS_PLATFORM_H

#include "resident_policy.h"
#include "viewport_order.h"

static inline BOOL DeferSoftwareDisplay(struct GfxBase *GfxBase)
{
    return OpenResource(DEFERRED_RESIDENT_RESOURCE) != NULL;
}

#endif
