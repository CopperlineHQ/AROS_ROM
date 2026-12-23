/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <graphics/sprite.h>
#include <graphics/modeid.h>
#include <hidd/gfx.h>

#include "intuition_intern.h"

/* Targets may replace these defaults through build_archspecific. */
UWORD int_MouseScaleX(const struct Screen *screen)
{
    return 1;
}

UWORD int_MouseScaleY(const struct Screen *screen)
{
    return 1;
}

void AddScreenViewPort(struct Screen *screen, struct IntuitionBase *IntuitionBase)
{
}

void RemoveScreenViewPort(struct Screen *screen, struct IntuitionBase *IntuitionBase)
{
}

BOOL ClearScreenOnOpen(const struct NewScreen *screen)
{
    return TRUE;
}

void RestoreDefaultScreen(struct IntuitionBase *IntuitionBase)
{
}

/* By default the public viewport list follows display depth. */
void BuildScreenViewPorts(struct IntuitionBase *IntuitionBase)
{
    struct ViewPort **tail = &IntuitionBase->ViewLord.ViewPort;
    struct Screen *screen;

    for (screen = IntuitionBase->FirstScreen; screen; screen = screen->NextScreen)
    {
        if (!(screen->ViewPort.Modes & VP_HIDE))
        {
            *tail = &screen->ViewPort;
            tail = &screen->ViewPort.Next;
        }
    }
    *tail = NULL;
}

void InitDefaultPreferences(struct Preferences *prefs)
{
}

ULONG FindLegacyScreenMode(const struct NewScreen *screen,
    struct IntuitionBase *IntuitionBase)
{
    return INVALID_ID;
}

void PreparePointerSprite(struct ExtSprite *sprite, struct BitMap *bitmap,
    BOOL legacy, IPTR width, struct IntuitionBase *IntuitionBase)
{
}

struct ExtSprite *AllocNativePointerSprite(const UWORD *data, IPTR width,
    IPTR height, struct IntuitionBase *IntuitionBase)
{
    return NULL;
}

BOOL SetDisplayPointerShape(OOP_Object *display,
    struct SharedPointer *pointer, struct BitMap *bitmap,
    struct IntuitionBase *IntuitionBase)
{
    OOP_MethodID HiddDisplayBase = GetPrivIBase(IntuitionBase)->ib_HiddDisplayBase;

    return HIDD_Display_SetCursorShape(display,
        HIDD_BM_OBJ(bitmap), pointer->xoffset, pointer->yoffset);
}
