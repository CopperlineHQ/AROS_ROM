/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check BOOPSI object lifetime and allocation cost for classes with
    only a few instances. Test both 1 MiB and expanded Amiga configurations.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/classes.h>
#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/intuition.h>

#define CLASS_COUNT 12
#define OBJECT_COUNT 3

struct Instance
{
    ULONG value;
    ULONG state;
};

AROS_UFH3(static IPTR, dispatch,
    AROS_UFHA(Class *, cls, A0),
    AROS_UFHA(Object *, obj, A2),
    AROS_UFHA(Msg, msg, A1))
{
    AROS_USERFUNC_INIT
    return DoSuperMethodA(cls, obj, msg);
    AROS_USERFUNC_EXIT
}

static int failures;

static void check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("OBJECT MEMORY FAIL: %s\n", what);
        failures++;
    }
}

int main(void)
{
    Class *classes[CLASS_COUNT] = {0};
    Object *objects[CLASS_COUNT][OBJECT_COUNT] = {{0}};
    IPTR before_classes, before_objects, after_objects, recovered;
    ULONG object_bytes = 0;
    BOOL compact = AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024;
    int i, j;

    Forbid();
    before_classes = AvailMem(MEMF_PUBLIC);
    for (i = 0; i < CLASS_COUNT; i++)
    {
        classes[i] = MakeClass(NULL, ROOTCLASS, NULL, sizeof(struct Instance), 0);
        if (!classes[i])
        {
            check(FALSE, "create a private BOOPSI class");
            goto cleanup;
        }
        classes[i]->cl_Dispatcher.h_Entry = (APTR)AROS_ASMSYMNAME(dispatch);
        object_bytes += OBJECT_COUNT * ((classes[i]->cl_ObjectSize + 7) & ~7UL);
    }

    before_objects = AvailMem(MEMF_PUBLIC);
    for (i = 0; i < CLASS_COUNT; i++)
    {
        for (j = 0; j < OBJECT_COUNT; j++)
        {
            struct Instance *instance;

            objects[i][j] = NewObjectA(classes[i], NULL, NULL);
            if (!objects[i][j])
            {
                check(FALSE, "instantiate a private class");
                goto cleanup;
            }

            instance = INST_DATA(classes[i], objects[i][j]);
            check(instance->value == 0 && instance->state == 0, "clear new instance data");
            instance->value = i * OBJECT_COUNT + j + 1;
        }
    }
    after_objects = AvailMem(MEMF_PUBLIC);
    bug("OBJECT MEMORY FOOTPRINT: %ld bytes for %lu bytes of instances\n",
        (long)(before_objects - after_objects), (unsigned long)object_bytes);
    check(before_objects >= after_objects, "measure object reservation");
    if (compact)
        check(before_objects - after_objects <= object_bytes + 64,
              "small heaps avoid per-class pool reservations");
    else
        check(before_objects - after_objects > object_bytes + 64,
              "expanded machines still use class pools");

    for (i = 0; i < CLASS_COUNT; i++)
        for (j = 0; j < OBJECT_COUNT; j++)
        {
            const struct Instance *instance = INST_DATA(classes[i], objects[i][j]);
            check(instance->value == i * OBJECT_COUNT + j + 1,
                  "objects retain independent instance data");
        }

cleanup:
    for (i = 0; i < CLASS_COUNT; i++)
    {
        for (j = 0; j < OBJECT_COUNT; j++)
            if (objects[i][j])
                DisposeObject(objects[i][j]);
        if (classes[i])
            check(FreeClass(classes[i]), "free the class after disposing its objects");
    }
    recovered = AvailMem(MEMF_PUBLIC);
    Permit();
    check(recovered == before_classes, "return class and object memory");
    bug("OBJECT MEMORY TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
