/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run from Startup-Sequence. The default case expects Ctrl-C after the
    prompt. The "wait" case expects a character after the first timeout.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static BOOL test_break(void)
{
    static const char message[] = "Waiting for Ctrl-C without a console read\n";
    unsigned int attempt;

    Write(Output(), message, sizeof(message) - 1);
    SetSignal(0, SIGBREAKF_CTRL_C);
    *(volatile UWORD *)0xdff1be = 0xbcb;
    for (attempt = 0; attempt < 50; ++attempt)
    {
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            return TRUE;
        Delay(5);
    }
    return FALSE;
}

static BOOL test_wait(void)
{
    static const char message[] = "Waiting for a console character with fragmented memory\n";
    APTR blocks[12];
    ULONG sizes[12], count = 0;
    BOOL fragmented, timed_out, received;

    Write(Output(), message, sizeof(message) - 1);
    while (count < sizeof(blocks) / sizeof(*blocks))
    {
        ULONG largest = AvailMem(MEMF_PUBLIC | MEMF_LARGEST);
        if (largest < 8192)
            break;
        sizes[count] = largest - 4096;
        blocks[count] = AllocMem(sizes[count], MEMF_PUBLIC);
        if (!blocks[count])
            break;
        ++count;
    }
    fragmented = AvailMem(MEMF_PUBLIC | MEMF_LARGEST) < 8192;
    *(volatile UWORD *)0xdff1be = 0xbce;
    timed_out = !WaitForChar(Input(), 100000) && IoErr() == 0;
    received = WaitForChar(Input(), 2000000);
    while (count > 0)
    {
        --count;
        FreeMem(blocks[count], sizes[count]);
    }
    bug("BOOT CONSOLE WAIT: fragmented %ld, timeout %ld, received %ld\n",
        (LONG)fragmented, (LONG)timed_out, (LONG)received);
    return fragmented && timed_out && received;
}

int main(int argc, char **argv)
{
    BOOL wait = argc > 1 && strcmp(argv[1], "wait") == 0;
    BOOL passed = wait ? test_wait() : test_break();
    bug("BOOT CONSOLE %s: %s\n", wait ? "WAIT" : "BREAK", passed ? "pass" : "fail");
    *(volatile UWORD *)0xdff1be = (wait ? 0xbcf : 0xbcc) + (passed ? 0 : 1);
    return passed ? RETURN_OK : RETURN_FAIL;
}
