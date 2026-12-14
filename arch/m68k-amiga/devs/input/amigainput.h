/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGA_INPUT_H
#define AMIGA_INPUT_H

#include <exec/nodes.h>

#define AMIGA_INPUT_RESOURCE "amigainput.resource"

enum AmigaInputChannel
{
    AMIGA_INPUT_KEYBOARD, AMIGA_INPUT_MOUSE, AMIGA_INPUT_CHANNELS
};

struct ExecBase;
struct AmigaInput;
typedef void (*AmigaInputEvent)(APTR context, APTR event);

/* Keyboard payloads are pHidd_Kbd_Event. Mouse payloads are
 * pHidd_Mouse_ExtEvent, whose prefix is the original mouse event. */
struct AmigaInput
{
    struct Node node;
    BOOL (*listen)(struct AmigaInput *, enum AmigaInputChannel,
                   AmigaInputEvent, APTR, struct ExecBase *);
    void (*unlisten)(struct AmigaInput *, enum AmigaInputChannel,
                     AmigaInputEvent, APTR, struct ExecBase *);
};

#endif
