/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Find a public OOP class
*/

#include <exec/lists.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <proto/exec.h>

#include "intern.h"
#include "hash.h"
#include "resident_policy.h"

#define MD(x) ((struct metadata *)x)

/*****************************************************************************

    NAME */
#include <proto/oop.h>

        AROS_LH1(APTR, OOP_FindClass,

/*  SYNOPSIS */
        AROS_LHA(CONST_STRPTR, classID, A0),

/*  LOCATION */
        struct Library *, OOPBase, 22, OOP)

/*  FUNCTION
        Finds a class with given ID in the list of public classes.

    INPUTS
        classID  - Public ID of the class to find.

    RESULT
        Pointer to a public class or NULL if there's no such class

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO
        OOP_AddClass()

    INTERNALS

    HISTORY
        V43.5 - Load the resident for a deferred class on first lookup.
        V42 - initial implementation

*****************************************************************************/

{
    AROS_LIBFUNC_INIT
    
    OOP_Class *classPtr;

    /* Class list is public, so we must avoid race conditions */
    ObtainSemaphoreShared(&GetOBase(OOPBase)->ob_ClassListLock);

    classPtr = (OOP_Class *)FindName((struct List *)&(GetOBase(OOPBase)->ob_ClassList), classID);

    /* Release lock on list */
    ReleaseSemaphore(&GetOBase(OOPBase)->ob_ClassListLock);
    
    if (!classPtr && classID && SysBase->ex_RamLibPrivate)
    {
        const struct DeferredResidentPolicy *policy = OpenResource(DEFERRED_RESIDENT_RESOURCE);
        const struct DeferredClass *entry = policy ? policy->classes : NULL;

        for (; entry && entry->id; ++entry)
        {
            struct Library *library = NULL;

            if (strcmp(entry->id, classID) != 0)
                continue;

            if (entry->type == NT_DEVICE)
            {
                /* The resident publishes its classes even if an open for
                 * a nonexistent unit fails. Do not start a hardware unit. */
                struct IOStdReq request = {0};
                request.io_Message.mn_Length = sizeof(request);
                if (!OpenDevice(entry->module, 255, (struct IORequest *)&request, 0))
                    CloseDevice((struct IORequest *)&request);
            }
            else
                library = OpenLibrary(entry->module, 0);

            ObtainSemaphoreShared(&GetOBase(OOPBase)->ob_ClassListLock);
            classPtr = (OOP_Class *)FindName(&GetOBase(OOPBase)->ob_ClassList, classID);
            ReleaseSemaphore(&GetOBase(OOPBase)->ob_ClassListLock);
            CloseLibrary(library);
            break;
        }
    }

    return classPtr;
    
    AROS_LIBFUNC_EXIT
}
