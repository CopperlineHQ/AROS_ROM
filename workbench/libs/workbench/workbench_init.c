/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Initialization of workbench.library.
*/

#include <aros/debug.h>
#include <aros/atomic.h>
#include <aros/symbolsets.h>

#include <string.h>

#include "workbench_intern.h"
#include LC_LIBDEFS_FILE
#include "handler.h"
#include "support.h"

static int WBInit(LIBBASETYPEPTR LIBBASE)
{
    /* Make sure that the libraries are opened in L_OpenLib() --------------*/
    WorkbenchBase->wb_Initialized = FALSE;

    /* Initialize our private lists ----------------------------------------*/
    NEWLIST(&(WorkbenchBase->wb_AppWindows));
    NEWLIST(&(WorkbenchBase->wb_AppIcons));
    NEWLIST(&(WorkbenchBase->wb_AppMenuItems));
    NEWLIST(&(WorkbenchBase->wb_HiddenDevices));

    /* Initialize our semaphores -------------------------------------------*/
    InitSemaphore(&(WorkbenchBase->wb_WorkbenchPortSemaphore));
    InitSemaphore(&(WorkbenchBase->wb_InitializationSemaphore));
    InitSemaphore(&(WorkbenchBase->wb_BaseSemaphore));
    
    /* Initialize handler message port -------------------------------------*/
    memset( &WorkbenchBase->wb_HandlerPort, 0, sizeof( WorkbenchBase->wb_HandlerPort ) );
    WorkbenchBase->wb_HandlerPort.mp_Flags   = PA_IGNORE;
    NEWLIST(&(WorkbenchBase->wb_HandlerPort.mp_MsgList));

    /* Initialize miscellanous variables -----------------------------------*/
    WorkbenchBase->wb_DefaultStackSize = AROS_STACKSIZE;
#ifdef WB_SMALL_MEMORY_LIMIT
    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= WB_SMALL_MEMORY_LIMIT)
        WorkbenchBase->wb_DefaultStackSize = WB_SMALL_TOOL_STACK;
#endif
D(bug("[WBLIB] WBInit: Using %d Bytes for DefaultStackSize\n", WorkbenchBase->wb_DefaultStackSize));

    return TRUE;
}

/* REMOVE THESE CALLS ONCE ABIv1 STABALIZES */
static BOOL openall(LIBBASETYPEPTR LIBBASE)
{
    if ((UtilityBase = TaggedOpenLibrary(TAGGEDOPEN_UTILITY))) {
        if ((DOSBase = TaggedOpenLibrary(TAGGEDOPEN_DOS))) {
            if ((IntuitionBase = TaggedOpenLibrary(TAGGEDOPEN_INTUITION))) {
                if ((IconBase = TaggedOpenLibrary(TAGGEDOPEN_ICON))) {
                    return TRUE;
                }
                CloseLibrary(IntuitionBase);
            }
            CloseLibrary(DOSBase);
        }
        CloseLibrary(UtilityBase);
    }
    return FALSE;
}

static int WBOpen(LIBBASETYPEPTR LIBBASE)
{
    ObtainSemaphore(&WorkbenchBase->wb_InitializationSemaphore);

    if (!WorkbenchBase->wb_Initialized && openall(LIBBASE))
    {
        struct CommandLineInterface *cli = Cli();

        if (cli)
            WorkbenchBase->wb_SearchPath = DuplicateSearchPath(cli->cli_CommandDir);
        WorkbenchBase->wb_Initialized = TRUE;
    }

    ReleaseSemaphore(&WorkbenchBase->wb_InitializationSemaphore);
    return WorkbenchBase->wb_Initialized;
}

/* AppWindow registration only needs the library's lists. Start the task
 * when a desktop registers or when there is a command for it to process. */
BOOL EnsureWorkbenchHandler(struct WorkbenchBase *WorkbenchBase)
{
    ObtainSemaphore(&WorkbenchBase->wb_InitializationSemaphore);

    if (!WorkbenchBase->wb_HandlerStarted)
    {
        BYTE signal = AllocSignal(-1);

        if (signal >= 0)
        {
            struct WorkbenchHandlerStartup startup = {
                WorkbenchBase, FindTask(NULL), 1UL << signal, FALSE
            };
            const struct TagItem tags[] = {
                {NP_Entry, (IPTR)WorkbenchHandler},
                {NP_Name, (IPTR)"Workbench Handler"},
                {NP_UserData, (IPTR)&startup},
                /* The worker loads tools and relays messages. Each tool
                 * gets its own stack, independent of this request. */
                {NP_StackSize, 6144},
                {TAG_DONE, 0}
            };

            if (CreateNewProc(tags))
            {
                Wait(startup.signal);
                if (startup.ready)
                {
                    /* Keep the library open for the task's lifetime. */
                    AROS_ATOMIC_INC(WorkbenchBase->LibNode.lib_OpenCnt);
                    WorkbenchBase->wb_HandlerStarted = TRUE;
                }
            }

            FreeSignal(signal);
        }
    }

    ReleaseSemaphore(&WorkbenchBase->wb_InitializationSemaphore);
    return WorkbenchBase->wb_HandlerStarted;
}

ADD2INITLIB(WBInit, 0);
ADD2OPENLIB(WBOpen, 0);
