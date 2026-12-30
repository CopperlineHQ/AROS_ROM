/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run first from Startup-Sequence. Inspect the active bounds inside each
 * child, including the case where a command has replaced the process stack. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/arossupport.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

enum { normal = 6144, large = 12288 };
static volatile ULONG process_size, cli_size, active_size;
static ULONG failures;

static LONG measure(void)
{
    struct Process *p = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();

    process_size = p->pr_StackSize;
    cli_size = cli ? cli->cli_DefaultStack * CLI_DEFAULTSTACK_UNIT : 0;
    active_size = (UBYTE *)p->pr_Task.tc_SPUpper - (UBYTE *)p->pr_Task.tc_SPLower;
    return RETURN_OK;
}

static void check(BOOL ran, CONST_STRPTR stage, ULONG expected)
{
    BOOL ok = ran && process_size == expected && cli_size == expected && active_size == expected;
    bug("STACK POLICY %s: process %lu, CLI %lu, active %lu, expected %lu %s\n",
        stage, process_size, cli_size, active_size, expected, ok ? "pass" : "FAIL");
    if (!ok)
        ++failures;
}

static void process(BPTR seg, ULONG request, ULONG expected)
{
    struct TagItem tags[] = {
        { NP_Seglist, seg }, { NP_FreeSeglist, FALSE }, { NP_Synchronous, TRUE },
        { NP_Cli, TRUE }, { request ? NP_StackSize : TAG_IGNORE, request }, { TAG_DONE, 0 }
    };
    active_size = 0;
    check(CreateNewProc(tags) != NULL, request ? "explicit" : "inherited", expected);
}

static void command(BPTR seg, ULONG request, ULONG expected)
{
    active_size = 0;
    LONG rc = RunCommand(seg, request, "\n", 1);
    bug("STACK POLICY RunCommand: requested %lu, active %lu\n", request, active_size);
    if (rc != RETURN_OK || active_size != expected)
        ++failures;
}

int main(int argc, char **argv)
{
    struct CommandLineInterface *cli = Cli();
    BOOL child = argc == 2 && !strcmp(argv[1], "CHILD");
    BPTR seg;
    LONG saved;

    measure();
    check(TRUE, child ? "SystemTags" : "initial", child ? large : normal);
    if (child || !cli)
        return failures ? RETURN_FAIL : RETURN_OK;
    seg = CreateSegList(measure);
    if (!seg)
        return RETURN_FAIL;
    process(seg, 2048, normal);
    process(seg, large, large);
    saved = cli->cli_DefaultStack;
    cli->cli_DefaultStack = large / CLI_DEFAULTSTACK_UNIT;
    process(seg, 0, large);
    cli->cli_DefaultStack = saved;
    command(seg, 2048, normal);
    command(seg, large, large);
    UnLoadSeg(seg);
    if (SystemTags("stackpolicy CHILD", NP_StackSize, large, TAG_DONE) != RETURN_OK)
        ++failures;
    bug("STACK POLICY TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
