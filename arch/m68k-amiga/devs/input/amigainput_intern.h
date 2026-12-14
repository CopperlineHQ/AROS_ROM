/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGA_INPUT_INTERN_H
#define AMIGA_INPUT_INTERN_H

#include <exec/interrupts.h>
#include <exec/semaphores.h>
#include <devices/timer.h>
#include "amigainput.h"

struct AmigaInputListener
{
    AmigaInputEvent event;
    APTR context;
};

struct AmigaInputBase
{
    struct AmigaInput resource;
    struct SignalSemaphore lock;
    /* One device consumer and one physical HIDD adapter can share a channel. */
    struct AmigaInputListener listeners[AMIGA_INPUT_CHANNELS][2];
    struct Interrupt keyboard_irq, mouse_vblank;
    struct Resource *cia;
    struct PotgoBase *potgo;
    struct timerequest timer;
    UWORD mouse_buttons, joydat;
    UBYTE reset_state;
};

#endif
