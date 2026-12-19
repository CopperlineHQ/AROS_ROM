/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check Paula transmit-buffer-empty acknowledgement with a replacement
    vector and the default AROS serial server chain. Run with serial idle.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/interrupts.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <proto/exec.h>
#include <proto/dos.h>

static volatile struct Custom * const chip = (volatile struct Custom *)0xdff000;
static volatile UWORD calls, pending;

static AROS_INTH1(onTransmit, APTR, data)
{
    AROS_INTFUNC_INIT

    (void)data;
    if (chip->intreqr & INTF_TBE)
        pending++;
    chip->intreq = INTF_TBE;
    if (++calls == 1)
        chip->intreq = INTF_SETCLR | INTF_TBE; /* Request another before returning. */
    else
        chip->intena = INTF_TBE;
    return FALSE;

    AROS_INTFUNC_EXIT
}

static BOOL exercise(BOOL direct)
{
    struct Interrupt irq = {0}, *old = NULL;
    UWORD saved;
    ULONG i;

    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Name = "TBE test";
    irq.is_Code = (VOID_FUNC)onTransmit;

    Disable();
    saved = chip->intreqr & INTF_TBE;
    calls = pending = 0;
    if (direct)
        old = SetIntVector(INTB_TBE, &irq);
    else
        AddIntServer(INTB_TBE, &irq);
    chip->intreq = INTF_SETCLR | INTF_TBE;
    chip->intena = INTF_SETCLR | INTF_TBE;
    Enable();

    for (i = 0; i < 5 && calls < 2; i++)
        Delay(1);

    Disable();
    chip->intena = INTF_TBE;
    chip->intreq = INTF_TBE;
    if (direct)
        SetIntVector(INTB_TBE, old);
    else
        RemIntServer(INTB_TBE, &irq);
    if (saved)
        chip->intreq = INTF_SETCLR | saved;
    Enable();

    bug("TBE %s: %lu calls, %lu pending at entry\n",
        direct ? "vector" : "chain", (ULONG)calls, (ULONG)pending);
    return calls == 2 && pending == (direct ? 2 : 0);
}

int main(void)
{
    BOOL direct, chain;

    if (chip->intenar & INTF_TBE)
    {
        bug("TBE SKIP: serial transmitter interrupt in use\n");
        return RETURN_WARN;
    }
    direct = exercise(TRUE);
    chain = exercise(FALSE);
    return direct && chain ? RETURN_OK : RETURN_FAIL;
}
