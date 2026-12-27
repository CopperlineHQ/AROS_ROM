/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run first from Startup-Sequence on a stock 512+512 KiB Amiga.
 * Optional modes exercise the first operation on an unopened console.
 * In "break" mode send Ctrl-C, in "read" mode type "ok" and Return.
 * "info" asks for the unit first and "retry" exercises a failed open.
 * "fragment" expects "ok" and Return with no room for a screen.
 * To test a short BCPL segment array, use the Workbench 1.3 command
 * C:Run >NIL: C:autoconsole background from Startup-Sequence. */
#include <aros/debug.h>
#include <devices/conunit.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <intuition/intuitionbase.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>

static BOOL console_info(struct InfoData *info)
{
    return DoPkt(GetConsoleTask(), ACTION_DISK_INFO, MKBADDR(info), 0, 0, 0, 0) &&
        info->id_VolumeNode && info->id_InUse &&
        ((struct IOStdReq *)info->id_InUse)->io_Unit;
}

static BOOL break_before_output(void)
{
    SetSignal(0, SIGBREAKF_CTRL_C);
    *(volatile UWORD *)0xdff1be = 0xb61;
    for (UWORD i = 0; i < 50; ++i)
    {
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            return IntuitionBase->FirstScreen == NULL;
        Delay(5);
    }
    return FALSE;
}

static BOOL retry_after_pressure(void)
{
    ULONG largest = AvailMem(MEMF_CHIP | MEMF_LARGEST);
    if (largest <= 16384)
        return FALSE;
    ULONG size = largest - 16384;
    APTR block = AllocMem(size, MEMF_CHIP);
    if (!block)
        return FALSE;
    LONG written = Write(Output(), "x", 1);
    LONG error = IoErr();
    FreeMem(block, size);
    return written == -1 && error == ERROR_NO_FREE_STORE && !IntuitionBase->FirstScreen;
}

static BOOL read_line(BOOL fragment)
{
    char buffer[8];
    APTR block = NULL;
    ULONG size = 0;
    if (fragment)
    {
        ULONG largest = AvailMem(MEMF_CHIP | MEMF_LARGEST);
        if (largest <= 6144)
            return FALSE;
        size = largest - 6144;
        block = AllocMem(size, MEMF_CHIP);
        if (!block)
            return FALSE;
    }
    *(volatile UWORD *)0xdff1be = 0xb62;
    BOOL result = Read(Input(), buffer, sizeof(buffer)) == 3 && !memcmp(buffer, "ok\n", 3);
    if (block)
    {
        result &= !IntuitionBase->FirstScreen;
        FreeMem(block, size);
    }
    return result;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "write";
    static const char text[] = "First application output\n";
    struct IOStdReq lib = {0};
    struct InfoData first = {0}, second = {0};
    struct Task *self = FindTask(NULL);
    if (!strcmp(mode, "background"))
    {
        struct Process *process = (struct Process *)self;
        /* A bad segment list can stall Run before this child ever starts.
         * Require a separately registered CLI and a working DOS call. */
        BOOL valid = Cli() && process->pr_TaskNum > 1 &&
            FindCliProc(process->pr_TaskNum) == process;
        bug("AUTO CONSOLE background: %s\n", valid ? "pass" : "fail");
        return valid ? RETURN_OK : RETURN_FAIL;
    }
    ULONG signals = self->tc_SigAlloc;
    BOOL result = GetConsoleTask() && IsInteractive(Input()) && IsInteractive(Output());
    BOOL cold = !IntuitionBase->FirstScreen && !FindTask("console.device");

    lib.io_Message.mn_Length = sizeof(lib);
    if (OpenDevice("console.device", CONU_LIBRARY, (struct IORequest *)&lib, 0))
        return RETURN_FAIL;
    CloseDevice((struct IORequest *)&lib);
    cold &= !IntuitionBase->FirstScreen && !FindTask("console.device");
    ULONG before = AvailMem(MEMF_ANY);

    if (!strcmp(mode, "break"))
        result &= break_before_output();
    else if (!strcmp(mode, "read") || !strcmp(mode, "fragment"))
        result &= read_line(!strcmp(mode, "fragment"));
    else if (!strcmp(mode, "info"))
        result &= console_info(&first);
    else if (!strcmp(mode, "retry"))
        result &= retry_after_pressure();

    result &= Write(Output(), text, sizeof(text) - 1) == sizeof(text) - 1;
    ULONG after = AvailMem(MEMF_ANY);
    if (strcmp(mode, "info"))
        result &= console_info(&first);
    result &= console_info(&second) && first.id_VolumeNode == second.id_VolumeNode &&
        first.id_InUse == second.id_InUse && FindTask("console.device");
    if (result && !strcmp(mode, "write"))
    {
        /* Our single line should follow the boot greeting. Flushing the
         * stream must not append a buffered greeting after that line. */
        struct IOStdReq *request = (struct IOStdReq *)first.id_InUse;
        struct ConUnit *unit = (struct ConUnit *)request->io_Unit;
        WORD row = unit->cu_YCP;
        BOOL flushed = Flush(Output());

        bug("AUTO CONSOLE write: row %ld -> %ld, changed signals %08lx\n",
            (LONG)row, (LONG)unit->cu_YCP, signals ^ self->tc_SigAlloc);
        result &= flushed && row > 1 && unit->cu_YCP == row;
    }
    struct Screen *screen = IntuitionBase->FirstScreen;
    BOOL visible = screen && screen->Width == 640 && screen->Height == 256 &&
        screen->RastPort.BitMap->Depth == 2;
    bug("AUTO CONSOLE %s: cold %ld, I/O %ld, visible %ld, free %lu -> %lu\n",
        mode, (LONG)cold, (LONG)result, (LONG)visible, before, after);
    result &= cold && visible && before > after && before - after >= 40960 &&
        self->tc_SigAlloc == signals;
    *(volatile UWORD *)0xdff1be = result ? 0xb63 : 0xb64;
    return result ? RETURN_OK : RETURN_FAIL;
}
