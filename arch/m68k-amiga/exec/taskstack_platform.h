/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Memory attributes of the stacks NewCreateTaskA() allocates.
*/

#ifndef EXEC_TASKSTACK_PLATFORM_H
#define EXEC_TASKSTACK_PLATFORM_H

#include <exec/memory.h>

/* Only the CPU uses a task stack. Take it from the top of RAM, next to the
 * supervisor and boot stacks. With only Chip RAM, the system tasks started
 * before boot then leave the bottom of Chip RAM free as Kickstart does, so
 * software that a bootblock loads over low Chip RAM misses their stacks. */
#define TASK_STACK_MEMFLAGS (MEMF_CLEAR | MEMF_REVERSE)

#endif
