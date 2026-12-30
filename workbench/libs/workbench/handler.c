/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    The Workbench Handler process and associated functions.
*/

#include <aros/debug.h>
#include <aros/atomic.h>

#include <exec/ports.h>
#include <utility/hooks.h>
#include <dos/dosextens.h>

#include <proto/alib.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <proto/utility.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <workbench/workbench.h>
#include <workbench/startup.h>

#include "workbench_intern.h"
#include "support.h"
#include "support_messages.h"
#include "handler.h"
#include "handler_support.h"

struct HandlerContext
{
    /* Ports and signals ---------------------------------------------------*/
    struct MsgPort *hc_CommandPort;        /* Command messages from the library */
    ULONG           hc_CommandSignal;      /* Signal bit field for the above */
    struct MsgPort *hc_StartupReplyPort;   /* Replies to startup messages */
    ULONG           hc_StartupReplySignal; /* Signal bit field for the above */
    struct MsgPort *hc_RelayReplyPort;     /* Replies to messages sent to the workbench application */
    ULONG           hc_RelayReplySignal;   /* Signal bit field for the above */
    struct MsgPort *hc_IntuitionPort;      /* Messages from Intuition */
    ULONG           hc_IntuitionSignal;    /* Signal bit field for the above */
    
    ULONG           hc_Signals;            /* Mask from all signals above */
    struct List    hc_HeldRelayMsgs;        /* Relay messages stored here if no workbench application is available */
};


/*** Prototypes *************************************************************/
static void Dispatch(struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase, ULONG signals);
static BOOL __Initialize_WB(struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase);
static VOID __Deinitialize_WB(struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase);

static VOID __HandleLaunch_WB(struct WBCommandMessage *message, struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase);
static VOID __HandleRelay_WB(struct WBCommandMessage *message, struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase);
static VOID __HandleIntuition_WB(struct IntuiMessage *message, struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase);

/*** Macros *****************************************************************/
#define Initialize()             (__Initialize_WB(hc, WorkbenchBase))
#define Deinitialize()           (__Deinitialize_WB(hc, WorkbenchBase))

#define HandleLaunch(message)    (__HandleLaunch_WB((message), hc, WorkbenchBase))
#define HandleRelay(message)     (__HandleRelay_WB((message), hc, WorkbenchBase))
#define HandleIntuition(message) (__HandleIntuition_WB((message), hc, WorkbenchBase))

/*** Entry point ************************************************************/
AROS_UFH3
(
    LONG, WorkbenchHandler,
    AROS_UFHA(STRPTR,            args,       A0),
    AROS_UFHA(ULONG,             argsLength, D0),
    AROS_UFHA(struct ExecBase *, SysBase,    A6)
)
{
    AROS_USERFUNC_INIT
    
    struct Task *task = FindTask(NULL);
    struct WorkbenchHandlerStartup *startup = task->tc_UserData;
    struct WorkbenchBase *WorkbenchBase = startup->base;
    BOOL ready;
    struct HandlerContext  context       = { 0 };
    struct HandlerContext *hc            = &context;
    
    SetConsoleTask(NULL);
    /*-- Initialization ----------------------------------------------------*/
    task->tc_UserData = WorkbenchBase;
    ready = Initialize();
    startup->ready = ready;
    Signal(startup->caller, startup->signal);
    if (!ready)
        return 20;
    
    for (;;)
        Dispatch(hc, WorkbenchBase, Wait(hc->hc_Signals));

    AROS_USERFUNC_EXIT
}

/* The built-in desktop already waits for messages. Reuse its process and
 * stack when it owns the service from the start. If another client already
 * needed the handler, leave that task and its outstanding replies alone. */
ULONG AttachDesktopHandler(struct WorkbenchBase *WorkbenchBase)
{
    struct Process *self = (struct Process *)FindTask(NULL);
    ULONG mask = 0;

    if (self->pr_Task.tc_Node.ln_Type != NT_PROCESS ||
        self->pr_ExitCode != DesktopExit || self->pr_ExitData != (IPTR)WorkbenchBase)
        return 0;

    ObtainSemaphore(&WorkbenchBase->wb_InitializationSemaphore);
    if (!WorkbenchBase->wb_HandlerStarted)
    {
        struct HandlerContext *hc = AllocMem(sizeof(*hc), MEMF_PUBLIC | MEMF_CLEAR);
        if (hc && Initialize())
        {
            AROS_ATOMIC_INC(WorkbenchBase->LibNode.lib_OpenCnt);
            WorkbenchBase->wb_DesktopHandler = hc;
            WorkbenchBase->wb_HandlerStarted = TRUE;
            mask = hc->hc_Signals;
        }
        else if (hc)
            FreeMem(hc, sizeof(*hc));
    }
    ReleaseSemaphore(&WorkbenchBase->wb_InitializationSemaphore);
    return mask;
}

void DispatchDesktopHandler(struct WorkbenchBase *WorkbenchBase, ULONG signals)
{
    struct HandlerContext *hc = WorkbenchBase->wb_DesktopHandler;
    if (hc && hc->hc_CommandPort->mp_SigTask == FindTask(NULL))
        Dispatch(hc, WorkbenchBase, signals);
}

/* Workbook has disposed its windows and classes. Applications can outlive
 * the desktop, so keep their original reply ports and the handler alive. */
void DesktopExit(void)
{
    struct Process *self = (struct Process *)FindTask(NULL);
    struct WorkbenchBase *WorkbenchBase = (APTR)self->pr_ExitData;
    struct HandlerContext *hc = WorkbenchBase->wb_DesktopHandler;

    if (hc && hc->hc_CommandPort->mp_SigTask == &self->pr_Task)
    {
        self->pr_Task.tc_Node.ln_Name = "Workbench Handler";
        for (;;)
            Dispatch(hc, WorkbenchBase, Wait(hc->hc_Signals));
    }
}

static void Dispatch(struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase, ULONG signals)
{
    /*== Messages from the library =====================================*/
    if (signals & hc->hc_CommandSignal)
    {
        struct WBCommandMessage *message;

        D(bug("[WBLIB] WorkbenchHandler: Got message(s) at command port\n"));

        while ((message = WBCM(GetMsg(hc->hc_CommandPort))) != NULL)
        {
            /* Handle the message */
            switch (message->wbcm_Type)
            {
                case WBCM_TYPE_LAUNCH:
                    D(bug("[WBLIB] WorkbenchHandler: Got WBCM_Launch message\n"));
                    HandleLaunch(message);
                    break;

                case WBCM_TYPE_RELAY:
                    D(bug("[WBLIB] WorkbenchHandler: Got WBCM_Relay message\n"));
                    HandleRelay(message);
                    break;
            }

            /* Deallocate the message */
            DestroyWBCM(message);
        }
    }

    /*== Message replies from started WB programs ======================*/
    if (signals & hc->hc_StartupReplySignal)
    {
        struct WBStartup *message;

        D(bug("[WBLIB] WorkbenchHandler: Got message(s) at startup reply port\n"));

        while ((message = WBS(GetMsg(hc->hc_StartupReplyPort))) != NULL)
        {
            if (message->sm_Message.mn_Node.ln_Type == NT_REPLYMSG)
            {
                D(bug("[WBLIB] WorkbenchHandler: Deallocating WBStartup message and arguments\n"));
                DestroyWBS(message);
            }
            else
            {
                /*
                    Eh, we should only get replies here. Just reply the
                    message and hope the sender will fail gracefully.
                */
                ReplyMsg((struct Message *) message);
            }
        }
    }

    /*== Message replies from the workbench application ================*/
    if (signals & hc->hc_RelayReplySignal)
    {
        struct WBHandlerMessage *message;

        D(bug("[WBLIB] WorkbenchHandler: Got message(s) at relay reply port\n"));

        while ((message = WBHM(GetMsg(hc->hc_RelayReplyPort))) != NULL)
        {
            if (message->wbhm_Message.mn_Node.ln_Type == NT_REPLYMSG)
            {
                D(bug("[WBLIB] WorkbenchHandler: Deallocating WBHandlerMessage\n"));
                if (message->wbhm_Type == WBHM_TYPE_HIDE)
                {
                    struct IntWBHandlerMessage *iwbhm = (struct IntWBHandlerMessage *)message;

                    D(bug("[WBLIB] WorkbenchHandler: Replying IntuiMessage because Type = "
                      "WBHM_TYPE_HIDE\n"));
                    ReplyMsg((struct Message *)iwbhm->iwbhm_Data.Hide.imsg);
                }
                DestroyWBHM(message);
            }
            else
            {
                /* FIXME: comment ;-) */
                ReplyMsg((struct Message *) message);
            }
        }

    }

    /*== Messages from Intuition =======================================*/
    if (signals & hc->hc_IntuitionSignal)
    {
        struct IntuiMessage *message;

        D(bug("[WBLIB] WorkbenchHandler: Got message(s) at intuition port\n"));

        while ((message = (struct IntuiMessage *) GetMsg(hc->hc_IntuitionPort)))
        {
            HandleIntuition(message); /* takes care of replying */
        }
    }
}

static BOOL __Initialize_WB
(
    struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase
)
{
    /* Create message ports ------------------------------------------------*/
    if
    (
           (hc->hc_StartupReplyPort   = CreateMsgPort()) != NULL
        && (hc->hc_RelayReplyPort = CreateMsgPort()) != NULL
        && (hc->hc_IntuitionPort      = CreateMsgPort()) != NULL
    )
    {
        NewList(&hc->hc_HeldRelayMsgs);

        /* Store command port ----------------------------------------------*/
        hc->hc_CommandPort   = &(WorkbenchBase->wb_HandlerPort);
        
        /* The two queues are drained together. Share a private signal so
         * DOS calls in the desktop cannot consume a command's Ctrl-F. */
        hc->hc_CommandPort->mp_SigBit = hc->hc_RelayReplyPort->mp_SigBit;

        /* Calculate and store signal flags --------------------------------*/
        hc->hc_CommandSignal      = 1UL << hc->hc_CommandPort->mp_SigBit;
        hc->hc_StartupReplySignal = 1UL << hc->hc_StartupReplyPort->mp_SigBit;
        hc->hc_RelayReplySignal   = 1UL << hc->hc_RelayReplyPort->mp_SigBit;
        hc->hc_IntuitionSignal    = 1UL << hc->hc_IntuitionPort->mp_SigBit;
        
        hc->hc_Signals = hc->hc_CommandSignal
                       | hc->hc_StartupReplySignal
                       | hc->hc_RelayReplySignal
                       | hc->hc_IntuitionSignal;
                       
        /* We're now ready to accept messages ------------------------------*/
        WorkbenchBase->wb_HandlerPort.mp_SigTask = FindTask(NULL);
        WorkbenchBase->wb_HandlerPort.mp_Flags   = PA_SIGNAL;
        
        /* Make sure to process messages that arrived before we were ready -*/
        Signal(FindTask(NULL), hc->hc_CommandSignal);
        
        /* Register ourselves with Intuition -------------------------------*/
        AlohaWorkbench(hc->hc_IntuitionPort);
        
        return TRUE;
    }
    else
    {
        Deinitialize();
        
        return FALSE;
    }
}

static VOID __Deinitialize_WB
(
    struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase
)
{
    /* Unregister ourselves with Intuition ---------------------------------*/
    if (hc->hc_CommandPort)
        AlohaWorkbench(NULL);
    
    /* We no longer accept messages ----------------------------------------*/
    WorkbenchBase->wb_HandlerPort.mp_Flags   = PA_IGNORE;
    WorkbenchBase->wb_HandlerPort.mp_SigTask = NULL;
    
    /* Deallocate message ports --------------------------------------------*/
    // FIXME: should we get & deallocate all queued messages?
    if (hc->hc_IntuitionPort != NULL)    DeleteMsgPort(hc->hc_IntuitionPort);
    if (hc->hc_RelayReplyPort != NULL)   DeleteMsgPort(hc->hc_RelayReplyPort);
    if (hc->hc_StartupReplyPort != NULL) DeleteMsgPort(hc->hc_StartupReplyPort);
}

static VOID __HandleLaunch_WB
(
    struct WBCommandMessage *message,
    struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase
)
{
    struct WBStartup *startup = message->wbcm_Data.Launch.Startup;
    struct TagItem *msgTags = (struct TagItem *)message->wbcm_Tags;
    struct TagItem *foundTag = NULL;

    STRPTR            name    = startup->sm_ArgList[0].wa_Name;
    BPTR              lock    = startup->sm_ArgList[0].wa_Lock;
    BPTR              home;
    BPTR              cd;
    IPTR              stacksize = WorkbenchBase->wb_DefaultStackSize;
    LONG              priority = 0;
    struct Process   *process;

    D(bug("[WBLIB] __HandleLaunch_WB('%s')\n", name));

    if (msgTags)
    {
        foundTag = FindTagItem(NP_StackSize, msgTags);
        if (foundTag != NULL)
        {
            stacksize = foundTag->ti_Data;
        }

        foundTag = FindTagItem(NP_Priority, msgTags);
        if (foundTag != NULL)
        {
            priority = foundTag->ti_Data;
        }

        FreeTagItems(msgTags);
    }

    /* Change directory to where the program resides */
    cd = CurrentDir(startup->sm_ArgList[0].wa_Lock);
    
    /* Load the program from disk */
    if (startup->sm_Segment == BNULL)
        startup->sm_Segment = LoadSeg(name);
    if (startup->sm_Segment == BNULL) goto error;
    
    /* Duplicate lock for NP_HomeDir */
    home = DupLock(lock);
    if (home == BNULL) goto error;

    const struct TagItem tags[]=
    {
        {NP_Seglist,    (IPTR)startup->sm_Segment       },
        {NP_FreeSeglist, TRUE                          },
        {NP_Name,       (IPTR)name                      },
        {NP_HomeDir,    (IPTR)home                      },
        {NP_StackSize,  stacksize                       },
        {NP_Priority,   priority                        },
        {NP_Input,      (IPTR)BNULL                     },
        {NP_Output,     (IPTR)BNULL                     },
        {NP_CurrentDir, (IPTR)BNULL                     },
        {TAG_DONE,      0                               }
    };

    D(bug("[WBLIB] __HandleLaunch_WB: Starting '%s' with %d stack\n", name, stacksize));
    
    /* Launch the program */
    process = CreateNewProc(tags);
    
    if (process != NULL)
    {
        D(bug("[WBLIB] __HandleLaunch_WB: Process created successfully @ %p\n", process));
        
        /* Setup startup message */
        startup->sm_Process              = &process->pr_MsgPort;
        startup->sm_Message.mn_ReplyPort = hc->hc_StartupReplyPort;
        
        /* Send startup message to program */
        PutMsg(startup->sm_Process, (struct Message *) startup);
    }
    
    goto done;
    
error:
    //FIXME: report error somehow?
    D(bug("[WBLIB] __HandleLaunch_WB: Failed to launch program. Deallocating resources.\n"));
    if (startup->sm_Segment != BNULL) UnLoadSeg(startup->sm_Segment);
    DestroyWBS(startup);
    
done:
    /* Restore current directory */
    CurrentDir(cd);
}

static VOID __HandleRelay_WB
(
    struct WBCommandMessage *message,
    struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase
)
{
    struct WBHandlerMessage *relaymsg = message->wbcm_Data.Relay.Message;
    
    D(bug("[WBLIB] __HandleRelay_WB: Relaying message to workbench application\n"));
    relaymsg->wbhm_Message.mn_ReplyPort = hc->hc_RelayReplyPort;

    if (WorkbenchBase->wb_WorkbenchPort)
    {
        D(bug("[WBLIB] __HandleRelay_WB: destination port %p\n", WorkbenchBase->wb_WorkbenchPort));
        PutMsg(WorkbenchBase->wb_WorkbenchPort, (struct Message *) relaymsg);

        /* Send held messages */
        if (!IsListEmpty(&hc->hc_HeldRelayMsgs))
            while((relaymsg = (struct WBHandlerMessage *)RemHead(&hc->hc_HeldRelayMsgs)) != NULL)
                PutMsg(WorkbenchBase->wb_WorkbenchPort, (struct Message *) relaymsg);
    }
    else
    {
        D(bug("[WBLIB] __HandleRelay_WB: destination port not available, keeping the message\n"));
        AddTail(&hc->hc_HeldRelayMsgs, (struct Node *)relaymsg);
    }
}

static void __HandleIntuition_WB
(
    struct IntuiMessage *message,
    struct HandlerContext *hc, struct WorkbenchBase *WorkbenchBase
)
{
    struct IntWBHandlerMessage *iwbhm;
    
    if (message->Class == IDCMP_WBENCHMESSAGE && WorkbenchBase->wb_WorkbenchPort)
    {
        switch (message->Code)
        {
            case WBENCHOPEN:
D(bug("[WBLIB] __HandleIntuition_WB: WBENCHOPEN\n"));
                iwbhm = CreateIWBHM(WBHM_TYPE_SHOW, hc->hc_RelayReplyPort);
                break;
            case WBENCHCLOSE:
D(bug("[WBLIB] __HandleIntuition_WB: WBENCHCLOSE\n"));
                iwbhm = CreateIWBHM(WBHM_TYPE_HIDE, hc->hc_RelayReplyPort);
                if (iwbhm)
                    iwbhm->iwbhm_Data.Hide.imsg = message;
                break;
            default:
                iwbhm = NULL;
                break;
        }
        
        if ((iwbhm != NULL) && (WorkbenchBase->wb_WorkbenchPort != NULL))
        {
D(bug("[WBLIB] __HandleIntuition_WB: Forwarding message to Workbench port @ %p\n", WorkbenchBase->wb_WorkbenchPort));
            PutMsg(WorkbenchBase->wb_WorkbenchPort, (struct Message *)iwbhm);
        
            /* Don't reply immediately if we're asked to close the WB,
               we'll do it when handling replied message, so that the WB
               will have a chance to close its windows.  */
            if (message->Code == WBENCHCLOSE)
                return;
        }
        else if (iwbhm)
            DestroyIWBHM(iwbhm);
    }
    
    ReplyMsg((struct Message *) message);
}
