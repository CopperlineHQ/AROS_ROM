/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGA_VIEWPORT_ORDER_H
#define AMIGA_VIEWPORT_ORDER_H

#include <exec/execbase.h>
#include <graphics/view.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <stddef.h>

struct DisplayOrder
{
    struct ViewPort *first;
    BOOL screens;
};

/* Intuition owns a separate front-to-back screen chain. Only use it
 * for its own View. Application views always use ViewPort.Next. */
static inline struct DisplayOrder GetDisplayOrder(struct View *view, struct GfxBase *GfxBase)
{
    struct DisplayOrder order = { view->ViewPort, FALSE };

    if (order.first && order.first->Next)
    {
        struct IntuitionBase *ibase;

        Forbid();
        ibase = (struct IntuitionBase *)FindName(&SysBase->LibList, "intuition.library");
        if (ibase && view == &ibase->ViewLord && ibase->FirstScreen)
        {
            order.first = &ibase->FirstScreen->ViewPort;
            order.screens = TRUE;
        }
        Permit();
    }
    return order;
}

static inline struct ViewPort *NextDisplayViewPort(const struct DisplayOrder *order,
                                                  struct ViewPort *vp)
{
    if (order->screens)
    {
        struct Screen *screen = (struct Screen *)((UBYTE *)vp - offsetof(struct Screen, ViewPort));
        return screen->NextScreen ? &screen->NextScreen->ViewPort : NULL;
    }
    return vp->Next;
}

#endif
