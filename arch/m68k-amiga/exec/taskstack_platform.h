/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Memory attributes of the stacks NewCreateTaskA() allocates.
*/

#ifndef EXEC_TASKSTACK_PLATFORM_H
#define EXEC_TASKSTACK_PLATFORM_H

#include <exec/memory.h>

/* Use the placement chosen for the boot stack in exec_boot(). */
#define TASK_STACK_MEMFLAGS (MEMF_CLEAR | PrivExecBase(SysBase)->PlatformData.StackMemFlags)

#endif
