/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on an idle native Amiga. Request all three level 3 sources together
    and check the requests still visible at each handler, as on a CD32.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/interrupts.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <proto/exec.h>
#include <proto/dos.h>

#define LEVEL3 (INTF_BLIT | INTF_VERTB | INTF_COPER)

static volatile struct Custom * const chip = (APTR)0xdff000;
static volatile UWORD pending[3], source[3], count;

static AROS_INTH1(record, APTR, data)
{
    AROS_INTFUNC_INIT

    if (count < 3)
    {
        source[count] = (IPTR)data;
        pending[count] = chip->intreqr & LEVEL3;
        count++;
    }
    /* A direct blitter vector acknowledges its own request. */
    if ((IPTR)data == INTB_BLIT)
        chip->intreq = INTF_BLIT;
    /* The kernel must recheck the enables before delivering Copper. */
    if ((IPTR)data == INTB_VERTB)
        chip->intena = INTF_COPER;
    return FALSE;

    AROS_INTFUNC_EXIT
}

int main(void)
{
    struct Interrupt irq[3] = {0}, *old;
    UWORD enabled, requested;
    BOOL deferred;
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        irq[i].is_Node.ln_Type = NT_INTERRUPT;
        irq[i].is_Node.ln_Pri = 100;
        irq[i].is_Node.ln_Name = "Level 3 test";
        irq[i].is_Code = (VOID_FUNC)record;
        irq[i].is_Data = (APTR)(IPTR)(INTB_COPER + i);
    }

    Forbid();
    Disable();
    enabled = chip->intenar & LEVEL3;
    if (enabled & (INTF_BLIT | INTF_COPER))
    {
        Enable();
        Permit();
        bug("LEVEL 3 SKIP: blitter or Copper interrupt in use\n");
        return RETURN_WARN;
    }
    requested = chip->intreqr & LEVEL3;
    AddIntServer(INTB_COPER, &irq[0]);
    AddIntServer(INTB_VERTB, &irq[1]);
    old = SetIntVector(INTB_BLIT, &irq[2]);
    chip->intena = INTF_SETCLR | LEVEL3;
    chip->intreq = INTF_SETCLR | LEVEL3;
    Enable();

    for (i = 0; i < 10000 && count < 2; i++)
        ;
    deferred = count == 2 && (chip->intreqr & INTF_COPER) != 0;
    chip->intena = INTF_SETCLR | INTF_COPER;
    for (i = 0; i < 10000 && count < 3; i++)
        ;

    Disable();
    chip->intena = LEVEL3;
    chip->intreq = LEVEL3;
    SetIntVector(INTB_BLIT, old);
    RemIntServer(INTB_VERTB, &irq[1]);
    RemIntServer(INTB_COPER, &irq[0]);
    chip->intreq = INTF_SETCLR | requested;
    chip->intena = INTF_SETCLR | enabled;
    Enable();
    Permit();

    bug("LEVEL 3 TEST: order %lu %lu %lu, deferred %lu\n",
        (ULONG)source[0], (ULONG)source[1], (ULONG)source[2], (ULONG)deferred);
    bug("LEVEL 3 TEST: %lu calls, pending %04lx %04lx %04lx\n",
        (ULONG)count, (ULONG)pending[0], (ULONG)pending[1], (ULONG)pending[2]);
    return count == 3 && deferred && source[0] == INTB_BLIT &&
        source[1] == INTB_VERTB && source[2] == INTB_COPER && pending[0] == LEVEL3 &&
        pending[1] == (INTF_VERTB | INTF_COPER) && pending[2] == INTF_COPER
        ? RETURN_OK : RETURN_FAIL;
}
