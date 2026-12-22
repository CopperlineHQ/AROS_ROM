/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include "lowlevel_intern.h"

/* Targets with controller event support replace this through build_archspecific. */
BOOL llCreateKeys(struct LowLevelBase *LowLevelBase, ULONG port, BOOL add)
{
    return FALSE;
}
