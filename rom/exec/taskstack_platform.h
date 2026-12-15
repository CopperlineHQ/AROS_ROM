/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Memory attributes of the stacks NewCreateTaskA() allocates.
*/

#ifndef EXEC_TASKSTACK_PLATFORM_H
#define EXEC_TASKSTACK_PLATFORM_H

#include <exec/memory.h>

/* A platform can override this header from its arch exec directory. */
#define TASK_STACK_MEMFLAGS MEMF_CLEAR

#endif
