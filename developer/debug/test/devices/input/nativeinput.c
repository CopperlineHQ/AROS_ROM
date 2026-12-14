/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#define __OOP_NOATTRBASES__
#include <aros/debug.h>
#include <devices/gameport.h>
#include <devices/inputevent.h>
#include <devices/keyboard.h>
#include <devices/rawkeycodes.h>
#include <dos/dos.h>
#include <exec/execbase.h>
#include <hidd/input.h>
#include <hidd/keyboard.h>
#include <hidd/mouse.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <string.h>

enum {
    KEY_DOWN = 1, KEY_UP = 2,
    MOUSE_MOVE = 1, MOUSE_DOWN = 2, MOUSE_UP = 4
};

static volatile UWORD kbd_events, mouse_events;

static BOOL Resident(const char *name)
{
    BOOL found;
    Forbid();
    found = FindName(&SysBase->LibList, name) != NULL;
    Permit();
    return found;
}

static void ObserveKey(APTR data, APTR event)
{
    UWORD code = ((struct pHidd_Kbd_Event *)event)->code;
    if (code == RAWKEY_A)
        kbd_events |= KEY_DOWN;
    if (code == (RAWKEY_A | IECODE_UP_PREFIX))
        kbd_events |= KEY_UP;
}

static void ObserveMouse(APTR data, APTR event)
{
    const struct pHidd_Mouse_ExtEvent *mouse = event;
    if (mouse->type == vHidd_Mouse_Motion && mouse->x == 7 && mouse->y == -4 &&
        (mouse->flags & vHidd_Mouse_Relative))
        mouse_events |= MOUSE_MOVE;
    if (mouse->button == vHidd_Mouse_Button1)
        mouse_events |= mouse->type == vHidd_Mouse_Press ? MOUSE_DOWN : MOUSE_UP;
}

static UWORD ReadDeviceEvents(struct IOStdReq *io, struct InputEvent *events, BOOL mouse)
{
    UWORD seen = 0;
    if (!CheckIO((struct IORequest *)io) || WaitIO((struct IORequest *)io))
        return 0;

    for (struct InputEvent *e = events; e != NULL; e = e->ie_NextEvent)
    {
        if (mouse && e->ie_Class == IECLASS_RAWMOUSE)
        {
            if (e->ie_Code == IECODE_NOBUTTON && e->ie_X == 7 && e->ie_Y == -4 &&
                (e->ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE))
                seen |= MOUSE_MOVE;
            if (e->ie_Code == IECODE_LBUTTON)
                seen |= MOUSE_DOWN;
            if (e->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX))
                seen |= MOUSE_UP;
        }
        else if (!mouse && e->ie_Class == IECLASS_RAWKEY)
        {
            if (e->ie_Code == RAWKEY_A)
                seen |= KEY_DOWN;
            if (e->ie_Code == (RAWKEY_A | IECODE_UP_PREFIX))
                seen |= KEY_UP;
        }
    }

    SendIO((struct IORequest *)io);
    return seen;
}

int main(int argc, char **argv)
{
    static const char *const libraries[] = {
        "inputclass.hidd", "mouse.hidd", "keyboard.hidd", "amigakbd.hidd", "amigamouse.hidd"
    };
    BOOL eager = argc > 1 && strcmp(argv[1], "eager") == 0;
    BOOL by_class = argc > 1 && strcmp(argv[1], "classes") == 0;
    BOOL policy = TRUE, loaded = FALSE, queued = FALSE, passed = FALSE;
    BOOL keyboard_open = FALSE, mouse_open = FALSE;
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *key = NULL, *mouse = NULL;
    struct Library *kh = NULL, *mh = NULL;
    OOP_Object *kbd_hidd = NULL, *mouse_hidd = NULL;
    OOP_AttrBase HiddInputAB = 0;
    UWORD keys = 0, pointer = 0;
    struct InputEvent key_data[8], mouse_data[8];

    for (unsigned int i = 0; i < sizeof(libraries)/sizeof(*libraries); ++i)
        policy &= Resident(libraries[i]) == eager;

    if (!port)
        goto cleanup;
    key = (struct IOStdReq *)CreateIORequest(port, sizeof(*key));
    mouse = (struct IOStdReq *)CreateIORequest(port, sizeof(*mouse));
    if (!key || !mouse)
        goto cleanup;
    keyboard_open = OpenDevice("keyboard.device", 0, (struct IORequest *)key, 0) == 0;
    mouse_open = OpenDevice("gameport.device", 0, (struct IORequest *)mouse, 0) == 0;
    if (!keyboard_open || !mouse_open)
        goto cleanup;

    for (unsigned int i = 0; i < sizeof(libraries)/sizeof(*libraries); ++i)
        policy &= Resident(libraries[i]) == eager;

    if (by_class &&
        (!OOP_FindClass(CLID_Hidd_Kbd) || !OOP_FindClass(CLID_Hidd_Mouse)))
        goto cleanup;

    kh = OpenLibrary("keyboard.hidd", 0);
    mh = OpenLibrary("mouse.hidd", 0);
    HiddInputAB = OOP_ObtainAttrBase(IID_Hidd_Input);
    loaded = kh && mh && Resident("amigakbd.hidd") && Resident("amigamouse.hidd");
    if (!loaded || !HiddInputAB)
        goto cleanup;

    struct TagItem key_tags[] = {
        {aHidd_Input_IrqHandler, (IPTR)ObserveKey}, {TAG_DONE, 0}
    };
    struct TagItem mouse_tags[] = {
        {aHidd_Input_IrqHandler, (IPTR)ObserveMouse}, {TAG_DONE, 0}
    };
    kbd_hidd = OOP_NewObject(NULL, CLID_Hidd_Kbd, key_tags);
    mouse_hidd = OOP_NewObject(NULL, CLID_Hidd_Mouse, mouse_tags);
    if (!kbd_hidd || !mouse_hidd)
        goto cleanup;

    key->io_Command = CMD_CLEAR;
    mouse->io_Command = CMD_CLEAR;
    DoIO((struct IORequest *)key);
    DoIO((struct IORequest *)mouse);
    key->io_Command = KBD_READEVENT;
    key->io_Data = key_data;
    key->io_Length = sizeof(key_data);
    mouse->io_Command = GPD_READEVENT;
    mouse->io_Data = mouse_data;
    mouse->io_Length = sizeof(mouse_data);
    SendIO((struct IORequest *)key);
    SendIO((struct IORequest *)mouse);
    queued = TRUE;
    bug("NATIVE INPUT READY\n");
    *(volatile UWORD *)0xdff1be = 0xb61;

    for (unsigned int tick = 0; tick < 200; ++tick)
    {
        keys |= ReadDeviceEvents(key, key_data, FALSE);
        pointer |= ReadDeviceEvents(mouse, mouse_data, TRUE);
        if (keys == (KEY_DOWN | KEY_UP) && pointer == (MOUSE_MOVE | MOUSE_DOWN | MOUSE_UP) &&
            keys == kbd_events && pointer == mouse_events)
        {
            passed = policy;
            break;
        }
        Delay(1);
    }

cleanup:
    if (queued)
    {
        if (!CheckIO((struct IORequest *)key))
            AbortIO((struct IORequest *)key);
        if (!CheckIO((struct IORequest *)mouse))
            AbortIO((struct IORequest *)mouse);
        WaitIO((struct IORequest *)key);
        WaitIO((struct IORequest *)mouse);
    }
    if (mouse_hidd)
        OOP_DisposeObject(mouse_hidd);
    if (kbd_hidd)
        OOP_DisposeObject(kbd_hidd);
    if (HiddInputAB)
        OOP_ReleaseAttrBase(IID_Hidd_Input);
    CloseLibrary(mh);
    CloseLibrary(kh);
    if (mouse_open)
        CloseDevice((struct IORequest *)mouse);
    if (keyboard_open)
        CloseDevice((struct IORequest *)key);
    if (mouse)
        DeleteIORequest((struct IORequest *)mouse);
    if (key)
        DeleteIORequest((struct IORequest *)key);
    if (port)
        DeleteMsgPort(port);

    bug("NATIVE INPUT TEST: policy %ld, drivers %ld, device %ld/%ld, HIDD %ld/%ld, %s\n",
        (LONG)policy, (LONG)loaded, (LONG)keys, (LONG)pointer, (LONG)kbd_events,
        (LONG)mouse_events, passed ? "pass" : "fail");
    return passed ? RETURN_OK : RETURN_FAIL;
}
