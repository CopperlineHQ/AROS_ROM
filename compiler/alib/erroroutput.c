/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include <dos/dosextens.h>
#include <proto/exec.h>

/*****************************************************************************

    NAME */
#include <proto/alib.h>

        BPTR ErrorOutput(

/*  SYNOPSIS */
        void)

/*  FUNCTION
        Returns the current error stream, falling back to the current
        output stream when no separate error stream is selected.

    INPUTS

    RESULT
        Error stream handle.

    NOTES
        This function is source-compatible with AmigaOS v4.

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

*****************************************************************************/
{
    /* Get pointer to process structure */
    struct Process *me=(struct Process *)FindTask(NULL);

    return me->pr_CES ? me->pr_CES : me->pr_COS;
}
