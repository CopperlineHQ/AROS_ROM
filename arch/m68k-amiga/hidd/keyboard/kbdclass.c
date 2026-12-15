/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: The main keyboard class.
*/

#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <hidd/hidd.h>
#include <hidd/input.h>

#include "kbd.h"

OOP_Object *AmigaKbd__Root__New(OOP_Class *cl, OOP_Object *o, struct pRoot_New *msg)
{
    struct kbd_staticdata *state = XSD(cl);
    struct Library *UtilityBase = TaggedOpenLibrary(TAGGEDOPEN_UTILITY);
    struct TagItem tags[] = {
        { aHidd_Name, (IPTR)"AmigaKbd" },
        { aHidd_HardwareName, (IPTR)"MOS 6570-036 Keyboard Controller" },
        { TAG_MORE, (IPTR)msg->attrList }
    };
    struct pRoot_New request = { .mID = msg->mID, .attrList = tags };
    AmigaInputEvent event;

    if (!UtilityBase)
        return NULL;
    event = (AmigaInputEvent)GetTagData(aHidd_Input_IrqHandler, 0, msg->attrList);
    CloseLibrary(UtilityBase);
    if (!event)
        return NULL;

    ObtainSemaphore(&state->sema);
    if (state->kbdhidd)
    {
        ReleaseSemaphore(&state->sema);
        return NULL;
    }

    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, &request.mID);
    if (o)
    {
        struct kbd_data *data = OOP_INST_DATA(cl, o);
        state->input = OpenResource(AMIGA_INPUT_RESOURCE);
        data->kbd_callback = event;
        OOP_GetAttr(o, aHidd_Input_IrqHandlerData, (IPTR *)&data->callbackdata);
        if (state->input && state->input->listen(state->input, AMIGA_INPUT_KEYBOARD,
                                                event, data->callbackdata, SysBase))
        {
            state->kbdhidd = o;
        }
        else
        {
            OOP_MethodID dispose = OOP_GetMethodID(IID_Root, moRoot_Dispose);
            OOP_DoSuperMethod(cl, o, &dispose);
            o = NULL;
        }
    }
    ReleaseSemaphore(&state->sema);
    return o;
}

VOID AmigaKbd__Root__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    struct kbd_staticdata *state = XSD(cl);
    struct kbd_data *data = OOP_INST_DATA(cl, o);

    ObtainSemaphore(&state->sema);
    if (state->kbdhidd == o)
    {
        state->input->unlisten(state->input, AMIGA_INPUT_KEYBOARD,
                              data->kbd_callback, data->callbackdata, SysBase);
        state->kbdhidd = NULL;
    }
    ReleaseSemaphore(&state->sema);
    OOP_DoSuperMethod(cl, o, msg);
}
