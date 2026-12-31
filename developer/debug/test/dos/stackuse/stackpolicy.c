/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run first from Startup-Sequence. Inspect the active bounds inside each
 * child, including the case where a command has replaced the process stack. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/arossupport.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

enum { normal = 6144, large = 12288 };
static volatile ULONG process_size, cli_size, active_size;
static volatile ULONG largest;
static ULONG bank = MEMF_PUBLIC;
static volatile BOOL in_bank;
static ULONG failures;

static LONG measure(void)
{
    struct Process *p = (struct Process *)FindTask(NULL);
    struct CommandLineInterface *cli = Cli();

    largest = AvailMem(bank | MEMF_LARGEST);
    in_bank = (TypeOfMem(p->pr_Task.tc_SPLower) & bank) == bank;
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

static void process(BPTR seg, ULONG request, ULONG expected, BOOL cli)
{
    struct TagItem tags[] = {
        { NP_Seglist, seg }, { NP_FreeSeglist, FALSE }, { NP_Synchronous, TRUE },
        { NP_Cli, cli }, { request || !cli ? NP_StackSize : TAG_IGNORE, request }, { TAG_DONE, 0 }
    };
    active_size = 0;
    BOOL ran = CreateNewProc(tags) != NULL;
    if (cli)
        check(ran, request ? "explicit" : "inherited", expected);
    else
    {
        bug("STACK POLICY no CLI: requested %lu, process %lu, active %lu\n",
            request, process_size, active_size);
        if (!ran || process_size != expected || cli_size || active_size != expected)
            ++failures;
    }
}

static void command(BPTR seg, ULONG request, ULONG expected)
{
    active_size = 0;
    LONG rc = RunCommand(seg, request, "\n", 1);
    bug("STACK POLICY RunCommand: requested %lu, active %lu\n", request, active_size);
    if (rc != RETURN_OK || active_size != expected)
        ++failures;
}

/* Leave a large low range and an 8 KiB high range in the preferred bank.
 * The stack must fit alongside the data without spilling into Chip RAM.
 * Slow RAM is reported as FAST on the split-memory A500. */
static void fragmented(BPTR seg)
{
    struct { UBYTE *addr; ULONG bytes; } held[16];
    ULONG n = 0, bytes;
    ULONG total = AvailMem(MEMF_PUBLIC | MEMF_TOTAL);
    ULONG data = 32768;

    if (total > 512 * 1024)
    {
        if (total > 1024 * 1024 || !AvailMem(MEMF_FAST | MEMF_TOTAL))
            return;
        bank = MEMF_FAST;
        data = 87144; /* Dune II's 87,140-byte public allocation, rounded up */
    }

    while ((bytes = AvailMem(bank | MEMF_LARGEST)) >= normal && n < 16)
    {
        held[n].addr = AllocMem(bytes, bank);
        if (!held[n].addr)
            break;
        held[n++].bytes = bytes;
    }
    if (!n || bytes >= normal || held[0].bytes < data + 16384)
        ++failures;
    else
    {
        /* With no command-sized Slow block left, Chip must still work. */
        if (bank == MEMF_FAST)
        {
            bank = MEMF_CHIP;
            command(seg, normal, normal);
            if (!in_bank)
                ++failures;
            bank = MEMF_FAST;
        }

        FreeMem(held[0].addr, data);
        FreeMem(held[0].addr + held[0].bytes - 8192, 8192);
        held[0].addr += data;
        held[0].bytes -= data + 8192;
        largest = 0;
        command(seg, normal, normal);
        bug("STACK POLICY fragmented: largest %lu bytes during command\n", largest);
        if (!in_bank || largest < data || AvailMem(bank | MEMF_LARGEST) < data)
            ++failures;
    }
    while (n)
    {
        --n;
        FreeMem(held[n].addr, held[n].bytes);
    }
    bank = MEMF_PUBLIC;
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
    struct MsgPort *ram = DeviceProc("RAM:");
    if (!ram || !ram->mp_SigTask)
        return RETURN_FAIL;
    struct Task *handler = ram->mp_SigTask;
    ULONG size = (UBYTE *)handler->tc_SPUpper - (UBYTE *)handler->tc_SPLower;
    bug("STACK POLICY RAM: %lu bytes\n", size);
    if (!size || size > 4096)
        ++failures;
    seg = CreateSegList(measure);
    if (!seg)
        return RETURN_FAIL;
    process(seg, 2048, normal, TRUE);
    process(seg, 2048, 4096, FALSE);
    process(seg, 4608, 4608, FALSE);
    process(seg, 0, normal, FALSE);
    process(seg, large, large, TRUE);
    saved = cli->cli_DefaultStack;
    cli->cli_DefaultStack = large / CLI_DEFAULTSTACK_UNIT;
    process(seg, 0, large, TRUE);
    cli->cli_DefaultStack = saved;
    command(seg, 2048, normal);
    command(seg, large, large);
    fragmented(seg);
    UnLoadSeg(seg);
    if (SystemTags("stackpolicy CHILD", NP_StackSize, large, TAG_DONE) != RETURN_OK)
        ++failures;
    bug("STACK POLICY TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
