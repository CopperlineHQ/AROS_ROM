/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#define DEBUG 0
#include <aros/debug.h>
#include <proto/arossupport.h>

#include <aros/libcall.h>
#include <exec/types.h>
#include <exec/io.h>
#include <dos/dosextens.h>
#include <libraries/lowlevel.h>

#include "lowlevel_intern.h"

static BOOL SetInputState(BOOL stop, struct LowLevelBase *LowLevelBase)
{
    struct Task *me = FindTask(NULL);
    struct MsgPort *port;
    struct IOStdReq *io;
    BOOL change = FALSE;
    BOOL success = TRUE;

    Forbid();
    if (LowLevelBase->ll_InputOwner == NULL)
        LowLevelBase->ll_InputOwner = me;

    if (LowLevelBase->ll_InputOwner != me)
        success = FALSE;
    else if (stop)
        change = (++LowLevelBase->ll_InputNest == 0);
    else if (LowLevelBase->ll_InputNest >= 0)
    {
        change = (--LowLevelBase->ll_InputNest < 0);
        if (change)
            LowLevelBase->ll_InputOwner = NULL;
    }
    Permit();

    if (!success || !change)
        return success;

    port = CreateMsgPort();
    io = port ? (struct IOStdReq *)CreateIORequest(port, sizeof(*io)) : NULL;
    if (io && OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0)
    {
        io->io_Command = stop ? CMD_STOP : CMD_RESET;
        success = DoIO((struct IORequest *)io) == 0;
        CloseDevice((struct IORequest *)io);
    }
    else
        success = FALSE;

    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);

    return success;
}

/*****************************************************************************

    NAME */
#include <proto/lowlevel.h>

      AROS_LH1(ULONG, SystemControlA,

/*  SYNOPSIS */
      AROS_LHA(struct TagItem *, tags, A1),

/*  LOCATION */
      struct LowLevelBase *, LowLevelBase, 12, LowLevel)

/*  FUNCTION
        Provides a mechanism to enable or disable selected system-level
        input and multitasking features under program control.  This
        function is intended for use by games or multimedia applications
        that require exclusive access to hardware input devices or
        want to temporarily suppress normal OS behaviour (such as
        keyboard shortcuts or multitasking).

        The desired controls are specified using a TagItem list.
        Each tag corresponds to a particular system feature or behaviour
        that may be disabled, enabled, or queried.

        Recognized tags include:

            SCON_TakeOverSys (BOOL)
                Forbid task switching or permit it again.

            SCON_KillReq (BOOL)
                Suppress or restore requesters for the current process.

            SCON_StopInput (BOOL)
                Stop or restart input processing.

            SCON_AddCreateKeys (ULONG)
                Request RAWKEY events for controller changes on the
                specified port. Support depends on the platform.

            SCON_RemCreateKeys (ULONG)
                Remove a matching request for that port.

    INPUTS
        tags - Pointer to a TagItem list specifying the system control
               operations to perform.  May be NULL, in which case the call
               does nothing and returns 0.

    RESULT
        Zero on success, otherwise the last tag that failed.

    BUGS
        This function's implementation is incomplete and not all control
        tags are acted upon in current releases.

    SEE ALSO
        SetJoyPortAttrsA(), ReadJoyPort(), utility.library/TagItem

    INTERNALS
        SystemControlA() modifies or queries global state flags held within
        lowlevel.library.  These flags are checked by the library's input
        handling routines to determine whether to pass events to the system
        or suppress them for exclusive mode operation.

*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    struct TagItem *tag, *tagp = tags;
    Tag failtag = 0;

    D(bug("[lowlevel] %s()\n", __func__);)

    while ((tag = LibNextTagItem(&tagp))) {
        switch (tag->ti_Tag)
        {
        case SCON_TakeOverSys:
                if (tag->ti_Data)
                    Forbid();
                else
                    Permit();
                break;
        case SCON_KillReq:
                {
                    struct Process *thisProc = (struct Process *)FindTask(NULL);
                    if (thisProc->pr_Task.tc_Node.ln_Type == NT_PROCESS)
                    {
                        if (tag->ti_Data)
                            thisProc->pr_WindowPtr = (APTR)-1;
                        else
                            thisProc->pr_WindowPtr = (APTR)0;
                    }
                }
                break;

        case SCON_StopInput:
                if (!SetInputState(tag->ti_Data != 0, LowLevelBase))
                    failtag = tag->ti_Tag;
                break;

        case SCON_AddCreateKeys:
        case SCON_RemCreateKeys:
                if (!llCreateKeys(LowLevelBase, tag->ti_Data, tag->ti_Tag == SCON_AddCreateKeys))
                    failtag = tag->ti_Tag;
                break;

        case SCON_CDReboot:
        default:
                D(bug("%s: Tag SCON_Dummy+%d, Data %p\n", __func__, tag->ti_Tag - SCON_Dummy, (APTR)tag->ti_Data));
                failtag = tag->ti_Tag;
                break;
        }
    }

    return failtag;

    AROS_LIBFUNC_EXIT
} /* SystemControlA */
