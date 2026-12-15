/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Amiga keyboard serial interrupt and mouse VBlank input.
*/

#include <aros/symbolsets.h>
#include <hardware/cia.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <hidd/keyboard.h>
#include <hidd/mouse.h>
#include <proto/cia.h>
#include <proto/exec.h>
#include <proto/potgo.h>
#include <proto/timer.h>

#include "amigainput_intern.h"
#include LC_LIBDEFS_FILE

#define CIAA   ((volatile struct CIA *)0xbfe001)
#define CUSTOM ((volatile struct Custom *)0xdff000)
#define MOUSE_POT_BITS 0x0f00

static void ReportInput(struct AmigaInputBase *base, enum AmigaInputChannel channel, APTR event)
{
    for (unsigned int i = 0; i < 2; ++i)
    {
        const struct AmigaInputListener *listener = &base->listeners[channel][i];
        if (listener->event)
            listener->event(listener->context, event);
    }
}

static AROS_INTH1(KeyboardInterrupt, struct AmigaInputBase *, base)
{
    AROS_INTFUNC_INIT

    struct Library *TimerBase = (struct Library *)base->timer.tr_node.io_Device;
    struct EClockVal start, now;
    struct pHidd_Kbd_Event event;
    UBYTE code;

    if (base->reset_state == 2)
        return 0;

    code = CIAA->ciasdr;
    CIAA->ciacra |= 0x40;
    ReadEClock(&start);

    code = ~((code >> 1) | (code << 7));
    event.flags = 0;
    event.code = code;
    if (code == 0x78)
    {
        if (++base->reset_state == 2)
        {
            ReportInput(base, AMIGA_INPUT_KEYBOARD, &event);
            return 0;
        }
    }
    else
    {
        ReportInput(base, AMIGA_INPUT_KEYBOARD, &event);
    }

    /* Emulators can send wheel keys without a release. */
    if (code == 0x7a || code == 0x7b)
    {
        event.code |= 0x80;
        ReportInput(base, AMIGA_INPUT_KEYBOARD, &event);
    }

    do {
        ReadEClock(&now);
    } while ((LONG)(now.ev_lo - start.ev_lo) < 80);

    CIAA->ciacra &= ~0x40;
    return 0;

    AROS_INTFUNC_EXIT
}

static AROS_INTH1(MouseVBlank, struct AmigaInputBase *, base)
{
    AROS_INTFUNC_INIT

    UWORD joydat = CUSTOM->joy0dat;
    UWORD potinp = CUSTOM->potinp;
    UWORD buttons = 0;

    if (!(CIAA->ciapra & 0x40))
        buttons |= 1;
    if (!(potinp & 0x0400))
        buttons |= 2;
    if (!(potinp & 0x0100))
        buttons |= 4;

    if (joydat == base->joydat && buttons == base->mouse_buttons)
        return 0;

    struct pHidd_Mouse_ExtEvent event = {
        .x = (BYTE)((UBYTE)joydat - (UBYTE)base->joydat),
        .y = (BYTE)((joydat >> 8) - (base->joydat >> 8)),
        .flags = vHidd_Mouse_Relative
    };

    base->joydat = joydat;
    if (event.x || event.y)
    {
        event.button = vHidd_Mouse_NoButton;
        event.type = vHidd_Mouse_Motion;
        ReportInput(base, AMIGA_INPUT_MOUSE, &event);
    }

    UWORD changed = buttons ^ base->mouse_buttons;
    for (unsigned int i = 0; changed && i < 3; ++i)
    {
        if (changed & (1 << i))
        {
            event.button = vHidd_Mouse_Button1 + i;
            event.type = (buttons & (1 << i)) ? vHidd_Mouse_Press : vHidd_Mouse_Release;
            ReportInput(base, AMIGA_INPUT_MOUSE, &event);
        }
    }
    base->mouse_buttons = buttons;
    return 0;

    AROS_INTFUNC_EXIT
}

static BOOL StartKeyboard(struct AmigaInputBase *base, struct ExecBase *SysBase)
{
    struct Resource *CiaBase = OpenResource("ciaa.resource");

    base->timer.tr_node.io_Message.mn_Length = sizeof(base->timer);
    if (!CiaBase || OpenDevice("timer.device", UNIT_ECLOCK, &base->timer.tr_node, 0))
        return FALSE;

    base->reset_state = 0;
    if (AddICRVector(CiaBase, 3, &base->keyboard_irq))
    {
        CloseDevice(&base->timer.tr_node);
        return FALSE;
    }
    base->cia = CiaBase;
    return TRUE;
}

static BOOL StartMouse(struct AmigaInputBase *base, struct ExecBase *SysBase)
{
    struct PotgoBase *PotgoBase = OpenResource("potgo.resource");
    UWORD allocated;

    if (!PotgoBase)
        return FALSE;
    allocated = AllocPotBits(MOUSE_POT_BITS);
    if (allocated != MOUSE_POT_BITS)
    {
        FreePotBits(allocated);
        return FALSE;
    }

    WritePotgo(MOUSE_POT_BITS, MOUSE_POT_BITS);
    CIAA->ciaddra &= ~0x40;
    CIAA->ciapra |= 0x40;
    CUSTOM->potgo = 0xff00;
    base->joydat = CUSTOM->joy0dat;
    base->mouse_buttons = 0;
    base->potgo = PotgoBase;
    AddIntServer(INTB_VERTB, &base->mouse_vblank);
    return TRUE;
}

static BOOL Listen(struct AmigaInput *input, enum AmigaInputChannel channel,
                   AmigaInputEvent event, APTR context, struct ExecBase *SysBase)
{
    struct AmigaInputBase *base = (struct AmigaInputBase *)input;
    struct AmigaInputListener *slot = NULL;
    BOOL active = FALSE, result = FALSE;

    ObtainSemaphore(&base->lock);
    for (unsigned int i = 0; i < 2; ++i)
    {
        struct AmigaInputListener *listener = &base->listeners[channel][i];
        if (listener->event == event && listener->context == context)
        {
            result = TRUE;
            goto end;
        }
        if (listener->event)
            active = TRUE;
        else
            slot = listener;
    }

    if (slot)
    {
        Disable();
        slot->context = context;
        slot->event = event;
        Enable();

        result = active || (channel == AMIGA_INPUT_KEYBOARD
                           ? StartKeyboard(base, SysBase) : StartMouse(base, SysBase));
        if (!result)
        {
            Disable();
            slot->event = NULL;
            Enable();
        }
    }

end:
    ReleaseSemaphore(&base->lock);
    return result;
}

static void Unlisten(struct AmigaInput *input, enum AmigaInputChannel channel,
                     AmigaInputEvent event, APTR context, struct ExecBase *SysBase)
{
    struct AmigaInputBase *base = (struct AmigaInputBase *)input;
    BOOL active = FALSE, removed = FALSE;

    ObtainSemaphore(&base->lock);
    Disable();
    for (unsigned int i = 0; i < 2; ++i)
    {
        struct AmigaInputListener *listener = &base->listeners[channel][i];
        if (listener->event == event && listener->context == context)
        {
            listener->event = NULL;
            removed = TRUE;
        }
        if (listener->event)
            active = TRUE;
    }
    Enable();

    if (removed && !active)
    {
        if (channel == AMIGA_INPUT_KEYBOARD)
        {
            struct Resource *CiaBase = base->cia;
            RemICRVector(CiaBase, 3, &base->keyboard_irq);
            CloseDevice(&base->timer.tr_node);
        }
        else
        {
            struct PotgoBase *PotgoBase = base->potgo;
            RemIntServer(INTB_VERTB, &base->mouse_vblank);
            FreePotBits(MOUSE_POT_BITS);
        }
    }
    ReleaseSemaphore(&base->lock);
}

static int Init(LIBBASETYPEPTR LIBBASE)
{
    LIBBASE->resource.listen = Listen;
    LIBBASE->resource.unlisten = Unlisten;
    InitSemaphore(&LIBBASE->lock);
    LIBBASE->keyboard_irq = (struct Interrupt) {
        .is_Node = { .ln_Type = NT_INTERRUPT, .ln_Name = "kbr" },
        .is_Data = LIBBASE,
        .is_Code = (APTR)KeyboardInterrupt
    };
    LIBBASE->mouse_vblank = (struct Interrupt) {
        .is_Node = { .ln_Type = NT_INTERRUPT, .ln_Pri = 10, .ln_Name = "Mouse VBlank server" },
        .is_Data = LIBBASE,
        .is_Code = (APTR)MouseVBlank
    };
    return TRUE;
}

ADD2INITLIB(Init, 0);
