/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Put wblaunch at the root of a writable scratch boot floppy. Run
 * "wblaunch TEST" before LoadWB with ENV: and ENVARC: available.
 * "wblaunch DESKTOP" starts Workbook and quits it while a child is alive.
 * The worker loads a second copy from DF0 using a real tool icon.
 *
 * For the Shell menu test put wblaunch only in DF0:Tools. Use
 * ENV: and ENVARC: as above, then "Path DF0:Tools ADD", "Stack 8192",
 * "wblaunch SHELL" at startup
 * and "wblaunch VERIFY" in S:Shell-Startup. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <exec/memory.h>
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
static BOOL write_icon(ULONG requested)
{
    static struct DiskObject icon = {
        .do_Magic = WB_DISKMAGIC, .do_Version = WB_DISKVERSION,
        .do_Gadget = { .Width = 16, .Height = 1, .Flags = GFLG_GADGIMAGE,
                       .GadgetRender = (APTR)1 },
        .do_Type = WBTOOL
    };
    static const struct Image image = {
        .Width = 16, .Height = 1, .Depth = 1, .ImageData = (UWORD *)1, .PlanePick = 1
    };
    UWORD data = 0xffff;
    BPTR file = Open(TOOL ".info", MODE_NEWFILE);
    if (!file)
        return FALSE;
    icon.do_StackSize = requested;
    BOOL ok = Write(file, (APTR)&icon, sizeof(icon)) == sizeof(icon) &&
              Write(file, (APTR)&image, sizeof(image)) == sizeof(image) &&
              Write(file, &data, sizeof(data)) == sizeof(data);
    return Close(file) && ok;
}

/* The scratch boot has no competing windows. Use the real menu shortcuts. */
static BOOL desktop_key(UWORD key)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(*io)) : NULL;
    BOOL ok = FALSE;

    if (io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0))
    {
        struct InputEvent event = { 0 };
        event.ie_Class = IECLASS_RAWKEY;
        event.ie_Code = key;
        event.ie_Qualifier = IEQUALIFIER_RCOMMAND;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &event;
        io->io_Length = sizeof(event);
        ok = DoIO((struct IORequest *)io) == 0;
        event.ie_Code |= IECODE_UP_PREFIX;
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    return ok;
}

static struct MsgPort *register_port(void)
{
    struct MsgPort *port = CreateMsgPort();
    if (!port)
        return NULL;
    port->mp_Node.ln_Name = PORT;
    Forbid();
    if (FindPort(PORT))
    {
        Permit();
        DeleteMsgPort(port);
        return NULL;
    }
    AddPort(port);
    Permit();
    return port;
}

static int child(struct WBStartup *startup)
{
    struct Process *self = (struct Process *)FindTask(NULL);
    struct MsgPort *port;

    if (!startup || !startup->sm_ArgList)
        return RETURN_FAIL;
    bug("WB LAUNCH: child stack %ld, arguments %ld\n",
        self->pr_StackSize, startup->sm_NumArgs);
    if (startup->sm_NumArgs != 2 ||
        !startup->sm_ArgList[0].wa_Lock || !startup->sm_ArgList[1].wa_Name)
        return RETURN_FAIL;
    CONST_STRPTR arg = startup->sm_ArgList[1].wa_Name;
    if (!strcmp(arg, "default stack"))
    {
        ULONG expected = AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024 ? 6144 : 16384;
        if (self->pr_StackSize != expected)
            return RETURN_FAIL;
    }
    else if (!strcmp(arg, "quit desktop"))
    {
        struct MsgPort *reply = startup->sm_Message.mn_ReplyPort;
        ULONG tick;

        if (!reply || !desktop_key(RAWKEY_Q))
            return RETURN_FAIL;
        for (tick = 0; tick < 200; ++tick)
        {
            Forbid();
            BOOL ready = FindTask("Workbench Handler") == reply->mp_SigTask &&
                         !FindTask("Workbench");
            Permit();
            if (ready)
                break;
            Delay(1);
        }
        if (tick == 200)
        {
            bug("WB LAUNCH FAIL: desktop did not quit with a live child\n");
            return RETURN_FAIL;
        }
    }
    else if (strcmp(arg, "argument with spaces") || self->pr_StackSize < TOOL_STACK)
        return RETURN_FAIL;
    Forbid();
    port = FindPort(PORT);
    if (port)
        Signal(port->mp_SigTask, 1UL << port->mp_SigBit);
    Permit();
    return port ? RETURN_OK : RETURN_FAIL;
}

/* Only a shell inheriting the desktop's command path can find VERIFY. */
static int shell_test(BOOL verify)
{
    static const char prompt[] =
        "A deliberately long inherited prompt for the Workbook Shell menu "
        "with its final characters beyond a short fixed buffer %N> ";
    struct MsgPort *port;
    BOOL ok = FALSE;

    if (verify)
    {
        struct Process *self = (struct Process *)FindTask(NULL);
        Forbid();
        port = FindPort(PORT);
        if (port && self->pr_StackSize == 8192)
        {
            Signal(port->mp_SigTask, 1UL << port->mp_SigBit);
            ok = TRUE;
        }
        Permit();
        bug("WB LAUNCH: Shell command stack %lu\n", self->pr_StackSize);
        return ok ? RETURN_OK : RETURN_FAIL;
    }

    char saved[258];
    if (!GetPrompt(saved, sizeof(saved)) || !SetPrompt(prompt))
        return RETURN_FAIL;
    BOOL started = StartWorkbench(0, NULL);
    SetPrompt(saved);
    if (!started)
        return RETURN_FAIL;
    Delay(100);
    Forbid();
    struct Process *desktop = (struct Process *)FindTask("Workbench");
    struct CommandLineInterface *cli = desktop ? BADDR(desktop->pr_CLI) : NULL;
    ok = cli && AROS_BSTR_strlen(cli->cli_CommandName) == sizeof("Workbench") - 1 &&
         !strcmp(AROS_BSTR_ADDR(cli->cli_CommandName), "Workbench") &&
         AROS_BSTR_strlen(cli->cli_Prompt) == sizeof(prompt) - 1 &&
         !strcmp(AROS_BSTR_ADDR(cli->cli_Prompt), prompt) &&
         !AROS_BSTR_strlen(cli->cli_SetName) && !AROS_BSTR_strlen(cli->cli_CommandFile);
    Permit();
    if (!ok)
    {
        bug("WB LAUNCH FAIL: desktop CLI strings\n");
        return RETURN_FAIL;
    }

    port = register_port();
    if (!port)
        return RETURN_FAIL;
    ULONG mask = 1UL << port->mp_SigBit;
    SetSignal(0, mask);
    ok = desktop_key(RAWKEY_W);
    ULONG tick;
    for (tick = 0; ok && tick < 500 && !(SetSignal(0, mask) & mask); ++tick)
        Delay(1);
    RemPort(port);
    DeleteMsgPort(port);
    ok = ok && tick < 500;
    bug("WB LAUNCH: Shell menu %s\n", ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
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
    if (argc == 2 && (!strcmp(argv[1], "SHELL") || !strcmp(argv[1], "VERIFY")))
        return shell_test(!strcmp(argv[1], "VERIFY"));
    BOOL desktop = argc == 2 && !strcmp(argv[1], "DESKTOP");
    if (!desktop && (argc != 2 || strcmp(argv[1], "TEST")))
        return RETURN_WARN;
    existing = Lock(TOOL ".info", ACCESS_READ);
    if (existing || IoErr() != ERROR_OBJECT_NOT_FOUND)
    {
        if (existing) UnLock(existing);
        return RETURN_FAIL;
    }
    if (desktop)
    {
        if (!StartWorkbench(0, NULL))
            return RETURN_FAIL;
        Delay(100);
    }
    port = register_port();
    if (!port)
        return RETURN_FAIL;

    if (write_icon(TOOL_STACK))
    {
        ULONG mask = 1UL << port->mp_SigBit;
        for (; launches < 4; ++launches)
        {
            if (desktop && launches == 2)
                args[0].ti_Data = (IPTR)"quit desktop";
            if (launches == 3)
            {
                if (!write_icon(0))
                    break;
                args[0].ti_Data = (IPTR)"default stack";
            }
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
    BOOL ok = stack && stack <= 6144 && launches == 4;
    bug("WB LAUNCH TEST: %lu launches, worker %lu bytes, %s\n",
        launches, stack, ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
