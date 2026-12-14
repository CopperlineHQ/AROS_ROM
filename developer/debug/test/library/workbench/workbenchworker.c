/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run before a desktop registers. AppWindow setup must work immediately.
    Registration then starts the worker and receives relayed updates.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <workbench/handler.h>

#include <string.h>

static int failures;
static BOOL drop_received;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("WORKBENCH WORKER FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL worker_exists(void)
{
    BOOL exists;

    Forbid();
    exists = FindTask("Workbench Handler") != NULL;
    Permit();
    return exists;
}

AROS_UFH2(static void, receive_drop,
    AROS_UFHA(struct MsgPort *, port, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT

    struct AppMessage *message = (struct AppMessage *)GetMsg(port);

    if (message)
    {
        drop_received = message->am_Type == AMTYPE_APPWINDOW &&
            message->am_ID == 1 && message->am_NumArgs == 1 &&
            strcmp(message->am_ArgList[0].wa_Name, "drop-test") == 0;
        ReplyMsg((struct Message *)message);
    }

    AROS_USERFUNC_EXIT
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct MsgPort app_port = {0};
    char *files[] = { "RAM:drop-test" };
    struct Window *window = NULL;
    struct AppWindow *app = NULL;
    BOOL registered = FALSE;
    BOOL received = FALSE;
    int tick;

    if (!check(port != NULL, "create desktop message port"))
        goto cleanup;

    window = OpenWindowTags(NULL, WA_Width, 120, WA_Height, 60,
                            WA_Title, (IPTR)"Workbench worker test", TAG_DONE);
    if (!check(window != NULL, "open a window"))
        goto cleanup;

    app_port.mp_Node.ln_Type = NT_MSGPORT;
    app_port.mp_Flags = PA_CALL;
    app_port.mp_SigTask = (struct Task *)receive_drop;
    NewList(&app_port.mp_MsgList);
    app = AddAppWindowA(1, 0, window, &app_port, NULL);
    if (!check(app != NULL, "register an AppWindow"))
        goto cleanup;
    check(SendAppWindowMessage(window, 1, files, 0, 0, 0, 0, 0) && drop_received,
          "deliver a drop directly to the AppWindow");
    check(!worker_exists(), "AppWindow registration and drop keep the worker dormant");

    registered = RegisterWorkbench(port);
    if (!check(registered, "register a desktop"))
        goto cleanup;
    check(worker_exists(), "registration starts the worker");
    check(!RegisterWorkbench(port), "second registration still fails");
    if (!check(UpdateWorkbenchObjectA("RAM:", WBDISK, NULL), "queue a desktop update"))
        goto cleanup;

    for (tick = 0; tick < 100 && !received; tick++)
    {
        struct WBHandlerMessage *message;

        while ((message = (struct WBHandlerMessage *)GetMsg(port)))
        {
            if (message->wbhm_Type == WBHM_TYPE_UPDATE &&
                message->wbhm_Data.Update.Type == WBDISK &&
                message->wbhm_Data.Update.Name &&
                strcmp(message->wbhm_Data.Update.Name, "RAM:") == 0)
                received = TRUE;
            ReplyMsg((struct Message *)message);
        }

        if (!received)
            Delay(1);
    }
    check(received, "the new worker relayed and accepted a reply to the update");

cleanup:
    if (registered)
        check(UnregisterWorkbench(port), "unregister the desktop");
    if (app)
        check(RemoveAppWindow(app), "remove the AppWindow");
    if (window)
        CloseWindow(window);
    if (port)
        DeleteMsgPort(port);
    bug("WORKBENCH WORKER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
