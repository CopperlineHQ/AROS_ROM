/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int32_t LONG;
struct DBufInfo {
    void *dbi_Link1;
    uint32_t dbi_Count1;
    unsigned dbi_SafeMessage, dbi_DispMessage;
    unsigned freed;
};
struct GfxBase {
    uint32_t VBCounter;
    struct DBufInfo *dbuf_pending;
};
#define PrivGBase(base) (base)
#define AROS_LIBFUNC_INIT
#define AROS_INTH1(name, type, arg) static int name(type arg)
#define AROS_INTFUNC_INIT
#define AROS_INTFUNC_EXIT
/* No tasks are waiting on the separate WaitTOF queue in this fixture. */
struct Node { void *ln_Name; };
#define IsListEmpty(queue) 1
#define ForeachNode(queue, node) for (; 0; )
#define Signal(task, signal) ((void)0)

static unsigned disabled;
static void Disable(void) { disabled++; }
static void Enable(void) { if (!disabled--) abort(); }
static void ReplyMsg(unsigned *message) { (*message)++; }

/* Retain the storage so that a late reply is deterministic and observable. */
static void FreeMem(struct DBufInfo *db, size_t size)
{
    if (!db || size != sizeof(*db) || db->freed++)
        abort();
}
