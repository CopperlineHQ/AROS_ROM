/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Cold boot from the ROM, without an external bootstrap stack. */
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <hardware/intbits.h>
#include <proto/dos.h>
#include <proto/exec.h>

static volatile ULONG calls, failures, depth;

/* Keep a large interrupt frame live across a nested supervisor call.
 * Touch one byte per cache line to keep the interrupt short on a 68000. */
static AROS_INTH1(probe, APTR, data)
{
    AROS_INTFUNC_INIT
    volatile UBYTE scratch[4096];
    ULONG i;

    (void)data;
    if ((IPTR)scratch < (IPTR)SysBase->SysStkLower ||
        (IPTR)(scratch + sizeof(scratch)) > (IPTR)SysBase->SysStkUpper)
        ++failures;
    else
    {
        depth = (IPTR)SysBase->SysStkUpper - (IPTR)scratch;
        for (i = 0; i < sizeof(scratch); i += 64)
            scratch[i] = (i >> 6) ^ calls;
        if (!(SetSR(0, 0) & 0x2000))
            ++failures;
        for (i = 0; i < sizeof(scratch); i += 64)
            if (scratch[i] != (UBYTE)((i >> 6) ^ calls))
                ++failures;
    }
    ++calls;
    return FALSE;
    AROS_INTFUNC_EXIT
}

int main(void)
{
    struct Interrupt irq = {0};
    ULONG size = (IPTR)SysBase->SysStkUpper - (IPTR)SysBase->SysStkLower;
    ULONG expected = !(SysBase->AttnFlags & AFF_68010) &&
                     AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024 ? 6144 : 8192;

    if (size != expected)
        ++failures;
    if (size >= 6144)
    {
        irq.is_Node.ln_Type = NT_INTERRUPT;
        irq.is_Node.ln_Name = "Supervisor stack test";
        irq.is_Code = (APTR)probe;
        AddIntServer(INTB_VERTB, &irq);
        Delay(50);
        RemIntServer(INTB_VERTB, &irq);
    }
    if (calls < 32)
        ++failures;
    bug("SUPER STACK TEST: %lu bytes, depth %lu, %lu interrupts, %lu failures\n",
        size, depth, calls, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
