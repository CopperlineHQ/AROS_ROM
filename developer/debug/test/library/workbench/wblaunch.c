/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Put wblaunch at the root of a writable scratch boot floppy. Run
 * "wblaunch TEST" before LoadWB with ENV: and ENVARC: available.
 * The worker loads a second copy from DF0 using a real tool icon. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <intuition/intuition.h>
#include <proto/workbench.h>
#include <workbench/startup.h>
#include <string.h>

#define TOOL "DF0:wblaunch"
#define PORT "AROS.wblaunch.test"
#define TOOL_STACK 24576

const char __stdiowin[] = "NIL:";

/* The native DiskObject and Image layouts match the classic .info file.
 * Pointer fields on disk are presence flags. */
static BOOL write_icon(void)
{
    static const struct DiskObject icon = {
        .do_Magic = WB_DISKMAGIC, .do_Version = WB_DISKVERSION,
        .do_Gadget = { .Width = 16, .Height = 1, .Flags = GFLG_GADGIMAGE,
                       .GadgetRender = (APTR)1 },
        .do_Type = WBTOOL, .do_StackSize = TOOL_STACK
    };
    static const struct Image image = {
        .Width = 16, .Height = 1, .Depth = 1, .ImageData = (UWORD *)1, .PlanePick = 1
    };
    UWORD data = 0xffff;
    BPTR file = Open(TOOL ".info", MODE_NEWFILE);
    if (!file)
        return FALSE;
    BOOL ok = Write(file, (APTR)&icon, sizeof(icon)) == sizeof(icon) &&
              Write(file, (APTR)&image, sizeof(image)) == sizeof(image) &&
              Write(file, &data, sizeof(data)) == sizeof(data);
    return Close(file) && ok;
}

static int child(struct WBStartup *startup)
{
    struct Process *self = (struct Process *)FindTask(NULL);
    struct MsgPort *port;

    if (!startup || !startup->sm_ArgList)
        return RETURN_FAIL;
    bug("WB LAUNCH: child stack %ld, arguments %ld\n",
        self->pr_StackSize, startup->sm_NumArgs);
    if (self->pr_StackSize < TOOL_STACK || startup->sm_NumArgs != 2 ||
        !startup->sm_ArgList[0].wa_Lock || !startup->sm_ArgList[1].wa_Name ||
        strcmp(startup->sm_ArgList[1].wa_Name, "argument with spaces"))
        return RETURN_FAIL;
    Forbid();
    port = FindPort(PORT);
    if (port)
        Signal(port->mp_SigTask, 1UL << port->mp_SigBit);
    Permit();
    return port ? RETURN_OK : RETURN_FAIL;
}

int main(int argc, char **argv)
{
    struct MsgPort *port;
    struct TagItem args[] = {
        { WBOPENA_ArgName, (IPTR)"argument with spaces" }, { TAG_DONE, 0 }
    };
    BPTR existing;
    ULONG stack = 0, tick, launches = 0;

    if (!argc)
        return child((struct WBStartup *)argv);
    if (argc != 2 || strcmp(argv[1], "TEST"))
        return RETURN_WARN;
    existing = Lock(TOOL ".info", ACCESS_READ);
    if (existing || IoErr() != ERROR_OBJECT_NOT_FOUND)
    {
        if (existing) UnLock(existing);
        return RETURN_FAIL;
    }
    port = CreateMsgPort();
    if (!port)
        return RETURN_FAIL;
    port->mp_Node.ln_Name = PORT;
    Forbid();
    if (FindPort(PORT))
    {
        Permit();
        DeleteMsgPort(port);
        return RETURN_FAIL;
    }
    AddPort(port);
    Permit();

    if (write_icon())
    {
        ULONG mask = 1UL << port->mp_SigBit;
        for (; launches < 3; ++launches)
        {
            SetSignal(0, mask);
            if (!OpenWorkbenchObjectA(TOOL, args))
            {
                bug("WB LAUNCH FAIL: launch tool, IoErr %ld\n", IoErr());
                break;
            }
            for (tick = 0; tick < 500 && !(SetSignal(0, mask) & mask); ++tick)
                Delay(1);
            if (tick == 500)
                break;
        }
    }
    else
        bug("WB LAUNCH FAIL: write tool icon, IoErr %ld\n", IoErr());
    DeleteFile(TOOL ".info");
    RemPort(port);
    DeleteMsgPort(port);
    Forbid();
    struct Task *worker = FindTask("Workbench Handler");
    if (worker)
        stack = (UBYTE *)worker->tc_SPUpper - (UBYTE *)worker->tc_SPLower;
    Permit();
    BOOL ok = stack && stack <= 6144 && launches == 3;
    bug("WB LAUNCH TEST: %lu launches, worker %lu bytes, %s\n",
        launches, stack, ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
