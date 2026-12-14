/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Graphics function OpenMonitor()
*/

#include <aros/atomic.h>
#include <aros/debug.h>
#include <graphics/monitor.h>
#include <proto/oop.h>

#include <stddef.h>
#include <string.h>

#include "graphics_intern.h"
#include "dispinfo.h"

/*****************************************************************************

    NAME */
#include <proto/graphics.h>

        AROS_LH2(struct MonitorSpec *, OpenMonitor,

/*  SYNOPSIS */
        AROS_LHA(STRPTR, monitor_name, A1),
        AROS_LHA(ULONG, display_id, D0),

/*  LOCATION */
        struct GfxBase *, GfxBase, 119, Graphics)

/*  FUNCTION

    INPUTS
        monitor_name - pointer to a null terminated string
        display_id   - optional 32 bit monitor/mode identifier

    RESULT
        mspc - pointer to an open MonitorSpec structure
               NULL if MonitorSpec could not be opened

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO
        CloseMonitor(), graphics/monitor.h

    INTERNALS

    HISTORY
        14-Dec-26 Look up deferred monitor specifications by name.


******************************************************************************/
{
    AROS_LIBFUNC_INIT

    struct MonitorSpec *mspc = NULL;

    D(bug("[GFX] OpenMonitor(%s)\n", monitor_name));

    if(monitor_name) {
        if(stricmp(monitor_name, DEFAULT_MONITOR_NAME)) {
            ObtainSemaphoreShared(GfxBase->MonitorListSemaphore);

            mspc = (struct MonitorSpec *)FindName(&GfxBase->MonitorList, monitor_name);
            D(bug("[OpenMonitor] Found spec 0x%p\n", mspc));

            ReleaseSemaphore(GfxBase->MonitorListSemaphore);

            if (!mspc)
            {
                struct gfxdisplay_data *display;

                ObtainSemaphoreShared(&CDD(GfxBase)->displaydb_sem);
                for (display = CDD(GfxBase)->mdisplay.display_next;
                     display; display = display->display_next)
                {
                    OOP_Object *sync;

                    if (!(display->display_flags & DF_Enabled))
                        continue;

                    sync = HIDD_DMEnum_FindSyncByName(display->display_dmenum, monitor_name);
                    if (sync)
                    {
                        OOP_GetAttr(sync, aHidd_Sync_MonitorSpec, (IPTR *)&mspc);
                        break;
                    }
                }
                ReleaseSemaphore(&CDD(GfxBase)->displaydb_sem);
            }
        } else
            mspc = GfxBase->default_monitor;
    } else if(display_id != INVALID_ID) {
        struct MonitorInfo info;

        if(GetDisplayInfoData(NULL, (UBYTE *)&info, sizeof(info), DTAG_MNTR, display_id) >= offsetof(struct MonitorInfo,
                ViewPosition))
            mspc = info.Mspc;
    } else
        mspc = GfxBase->default_monitor;

    if(mspc)
        AROS_ATOMIC_INC(mspc->ms_OpenCount);

    return mspc;

    AROS_LIBFUNC_EXIT
} /* OpenMonitor */
