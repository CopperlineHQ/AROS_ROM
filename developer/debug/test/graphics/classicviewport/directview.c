/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <string.h>

static ULONG failures;

/* Sample the hardware request after the previous field has finished.
 * A missing list must fail the test, not leave it waiting for an IRQ. */
static void checkCopper(BOOL expected, CONST_STRPTR stage)
{
    volatile struct Custom *custom = (APTR)0xdff000;
    WaitTOF();
    WaitTOF();
    custom->intreq = INTF_COPER;
    WaitTOF();
    if (((custom->intreqr & INTF_COPER) != 0) != expected)
    {
        bug("DIRECT VIEW FAIL: %s\n", stage);
        failures++;
    }
}

int main(void)
{
    /* A complete list, without MakeVPort() or MrgCop(). Signal once per
     * field after line 64. The second program just waits forever. */
    static const UWORD program[] = {
        0x0100, 0x0200, 0x4001, 0xfffe, 0x009c, INTF_SETCLR | INTF_COPER,
        0xffff, 0xfffe
    };
    volatile struct Custom *custom = (APTR)0xdff000;
    struct View *saved = GfxBase->ActiView;
    struct View view = {0};
    struct ViewPort vp = {0};
    struct cprlist field = {0};
    UWORD enabled, pending;
    UWORD *list = AllocMem(sizeof(program), MEMF_CHIP);

    if (!list)
        return RETURN_FAIL;
    memcpy(list, program, sizeof(program));
    field.start = list;
    field.MaxCount = 4;
    vp.DWidth = 320;
    vp.DHeight = 200;
    view.ViewPort = &vp;
    view.LOFCprList = &field;

    enabled = custom->intenar & INTF_COPER;
    custom->intena = INTF_COPER;
    pending = custom->intreqr & INTF_COPER;
    LoadView(&view);
    checkCopper(TRUE, "run application list");
    field.start = list + 6;
    field.MaxCount = 1;
    LoadView(&view);
    checkCopper(FALSE, "switch lists on the same View");
    field.start = list;
    field.MaxCount = 4;
    LoadView(&view);
    checkCopper(TRUE, "reload application list");
    vp.Modes |= VP_HIDE;
    LoadView(&view);
    checkCopper(FALSE, "ignore a hidden viewport");
    vp.Modes &= ~VP_HIDE;
    field.start = NULL;
    LoadView(&view);
    checkCopper(FALSE, "ignore an empty list");
    field.start = list;
    LoadView(&view);
    checkCopper(TRUE, "restore a visible viewport");
    LoadView(NULL);
    checkCopper(FALSE, "blank the display");
    LoadView(saved);
    WaitTOF();
    WaitTOF();
    custom->intreq = INTF_COPER;
    custom->intreq = INTF_SETCLR | pending;
    custom->intena = INTF_SETCLR | enabled;
    FreeMem(list, sizeof(program));
    bug("DIRECT VIEW TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
