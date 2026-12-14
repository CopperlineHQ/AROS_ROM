/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check disk library loading and the idle worker on a native Amiga.
    Run from the Library test directory with its Libs/dummy.library.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#define WORKER_NAME "Lib & Dev Loader Daemon"

struct LoadRequest
{
    struct Message done;
    const char *name;
    BOOL failed_as_expected;
};

static int failures;

static void check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("LOADER WORKER FAIL: %s\n", what);
        failures++;
    }
}

static BOOL worker_exists(void)
{
    BOOL exists;

    Forbid();
    exists = FindTask(WORKER_NAME) != NULL;
    Permit();
    return exists;
}

static BOOL wait_worker(BOOL expected)
{
    int tick;

    for (tick = 0; tick < 25; tick++)
    {
        if (worker_exists() == expected)
            return TRUE;
        Delay(1);
    }
    return FALSE;
}

AROS_UFH3(static LONG, load_missing,
    AROS_UFHA(STRPTR, args, A0),
    AROS_UFHA(ULONG, length, D0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT

    struct LoadRequest *request = FindTask(NULL)->tc_UserData;
    struct Library *base = OpenLibrary(request->name, 0);

    request->failed_as_expected = base == NULL;
    if (base)
        CloseLibrary(base);
    PutMsg(request->done.mn_ReplyPort, &request->done);

    return RETURN_OK;
    AROS_USERFUNC_EXIT
}

int main(void)
{
    struct LoadRequest requests[] = {
        { .name = "PROGDIR:Libs/loaderworker-missing-a.library" },
        { .name = "PROGDIR:Libs/loaderworker-missing-b.library" }
    };
    BOOL keep_worker = AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024;
    struct Library *library;
    struct MsgPort *replies;
    unsigned int i, launched = 0;

    check(wait_worker(keep_worker), "idle worker matches the RAM configuration");

    library = OpenLibrary("PROGDIR:Libs/dummy.library", 1);
    check(library && library->lib_Version == 1, "open a library from disk");
    if (library)
        CloseLibrary(library);
    check(wait_worker(keep_worker), "worker drains a successful disk load");

    replies = CreateMsgPort();
    check(replies != NULL, "create a reply port");
    if (replies)
    {
        /* Submit distinct requests from separate processes. */
        for (i = 0; i < sizeof(requests) / sizeof(requests[0]); i++)
        {
            requests[i].done.mn_ReplyPort = replies;
            if (CreateNewProcTags(NP_Entry, (IPTR)load_missing,
                                  NP_UserData, (IPTR)&requests[i], TAG_DONE))
                launched++;
        }
        check(launched == sizeof(requests) / sizeof(requests[0]), "start both callers");

        while (launched > 0)
        {
            struct LoadRequest *request;

            WaitPort(replies);
            request = (struct LoadRequest *)GetMsg(replies);
            check(request && request->failed_as_expected, "missing library returns to its caller");
            launched--;
        }
        DeleteMsgPort(replies);
    }
    check(wait_worker(keep_worker), "worker drains concurrent missing-library requests");
    bug("LOADER WORKER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
