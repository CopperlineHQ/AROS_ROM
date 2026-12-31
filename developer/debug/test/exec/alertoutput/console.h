/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef void *APTR;
typedef unsigned char UBYTE;
typedef unsigned int ULONG;
typedef const char *CONST_STRPTR;

#include <alert_platform.h>
struct ExecBase { char AlertBuffer[SYSTEM_ALERT_SIZE]; };
struct KernelBase { char text[8192]; unsigned used; };
static struct KernelBase console;

static void krnPutC(char ch, struct KernelBase *kernel)
{
    assert(kernel->used < sizeof(kernel->text));
    kernel->text[kernel->used++] = ch;
}

#include <_displayalert.c>
#include <alert_output.h>

#define PrivExecBase(sys) (sys)
#define KrnDisplayAlert(code, text) krnDisplayAlert(text, &console)
#define KrnPutChar(ch) krnPutC(ch, &console)
#include <alert_stream.h>
