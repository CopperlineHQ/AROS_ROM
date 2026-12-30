/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run C:bootreuse from S:Startup-Sequence on a floppy with the ROM shell.
*/

#include <aros/debug.h>
#include <dos/cliinit.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#include <string.h>

static int failures;

static void check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("BOOT REUSE FAIL: %s\n", what);
        failures++;
    }
}

int main(int argc, char **argv)
{
    static const char message[] = "Floppy boot console output\n";
    struct Process *process = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();
    BOOL boot_task_exists;

    check(cli != NULL, "the initial CLI is available");
    check(process->pr_ConsoleTask && IsInteractive(Input()) &&
          IsInteractive(Output()), "input and output share the interactive console");
    check(process->pr_WindowPtr != (APTR)-1, "the floppy CLI allows DOS requesters");
    if (argc < 2 || strcmp(argv[1], "CHILD") != 0)
    {
        struct FileHandle *output = BADDR(Output());
        check(output && output->fh_Buf == BNULL,
              "the boot banner leaves the output buffer unallocated");
    }
    check(FPuts(Output(), message) == 0 && Flush(Output()),
          "console accepts the first buffered application output");

    if (argc < 2 || strcmp(argv[1], "CHILD") != 0)
    {
        if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024)
        {
            /* Exercise both filesystem paths before checking the live
             * handler's footprint on a floppy boot. */
            BPTR lock = Lock("DF0:S/Startup-Sequence", ACCESS_READ);
            check(lock != BNULL, "read the boot floppy directory");
            if (lock)
                UnLock(lock);
            lock = Lock("DF0:S/bootreuse-missing", ACCESS_READ);
            check(!lock && IoErr() == ERROR_OBJECT_NOT_FOUND,
                  "missing file returns a normal filesystem error");
            if (lock)
                UnLock(lock);

            Forbid();
            struct Task *handler = FindTask("DF0");
            ULONG stack = handler ? (IPTR)handler->tc_SPUpper - (IPTR)handler->tc_SPLower : 0;
            Permit();
            check(stack && stack <= 8192, "floppy handler fits an 8 KiB stack budget");
        }
        Forbid();
        boot_task_exists = FindTask("Boot Mount") != NULL;
        Permit();
        check(!boot_task_exists, "no separate boot process remains waiting");
        check(process->pr_StackSize == 6144 && cli &&
              cli->cli_DefaultStack * CLI_DEFAULTSTACK_UNIT == 6144,
              "the boot process and its commands use 6 KiB stacks");
        check(SystemTags("C:bootreuse CHILD",
                         SYS_Input, Input(), SYS_Output, Output(),
                         SYS_Asynch, FALSE, TAG_DONE) == RETURN_OK,
              "a synchronous child retains the console and requester policy");
        bug("BOOT REUSE TEST: %d failures\n", failures);
    }

    return failures ? RETURN_FAIL : RETURN_OK;
}
