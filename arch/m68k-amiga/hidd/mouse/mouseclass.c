/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: The main mouse class.
*/

#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <hidd/hidd.h>
#include <hidd/input.h>

#include "mouse.h"

OOP_Object *AmigaMouse__Root__New(OOP_Class *cl, OOP_Object *o, struct pRoot_New *msg)
{
    struct mouse_staticdata *state = MSD(cl);
    struct Library *UtilityBase = TaggedOpenLibrary(TAGGEDOPEN_UTILITY);
    struct TagItem tags[] = {
        { aHidd_Name, (IPTR)"AmigaMouse" },
        { aHidd_HardwareName, (IPTR)"Amiga(tm) Serial Mouse" },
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
    if (state->mousehidd)
    {
        ReleaseSemaphore(&state->sema);
        return NULL;
    }

    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, &request.mID);
    if (o)
    {
        struct mouse_data *data = OOP_INST_DATA(cl, o);
        state->input = OpenResource(AMIGA_INPUT_RESOURCE);
        data->mouse_callback = event;
        OOP_GetAttr(o, aHidd_Input_IrqHandlerData, (IPTR *)&data->callbackdata);
        if (state->input && state->input->listen(state->input, AMIGA_INPUT_MOUSE,
                                                event, data->callbackdata, SysBase))
        {
            state->mousehidd = o;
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

VOID AmigaMouse__Root__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    struct mouse_staticdata *state = MSD(cl);
    struct mouse_data *data = OOP_INST_DATA(cl, o);

    ObtainSemaphore(&state->sema);
    if (state->mousehidd == o)
    {
        state->input->unlisten(state->input, AMIGA_INPUT_MOUSE,
                              data->mouse_callback, data->callbackdata, SysBase);
        state->mousehidd = NULL;
    }
    ReleaseSemaphore(&state->sema);
    OOP_DoSuperMethod(cl, o, msg);
}

/***** Mouse::Get()  ***************************************/
VOID AmigaMouse__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    ULONG              idx;

    if (IS_HIDDMOUSE_ATTR(msg->attrID, idx)) {
        switch (idx) {
            case aoHidd_Mouse_State:
                return;

            case aoHidd_Mouse_RelativeCoords:
                *msg->storage = TRUE;
                return;

            case aoHidd_Mouse_Extended:
                *msg->storage = FALSE;
                return;
        }

    }

    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}
