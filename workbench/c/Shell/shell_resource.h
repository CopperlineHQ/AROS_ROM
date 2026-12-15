#ifndef SHELL_RESOURCE_H
#define SHELL_RESOURCE_H

/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <exec/libraries.h>
#include <dos/bptr.h>

/* Private boot interface between shell.resource and the ROM's DOS. */
struct ShellBase
{
    struct Library library;
    BPTR builtin_cli;
    APTR builtin_entry;
};

#endif
