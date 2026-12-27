/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <exec/execbase.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "dos_platform.h"

/* A program driving the Copper directly can still use an Intuition
 * window for input. A default disk requester would block that program
 * behind its own display. Let it handle the missing volume instead. */
BOOL dos_PrivateDisplay(struct IntuitionBase *ibase)
{
    BOOL private = FALSE;
    struct Window *win;

    Forbid();
    win = ibase->ActiveWindow;
    if (win && win->UserPort && win->UserPort->mp_SigTask == FindTask(NULL))
    {
        struct GfxBase *GfxBase = (APTR)FindName(&SysBase->LibList, "graphics.library");
        struct View *view = GfxBase ? GfxBase->ActiView : NULL;

        /* The caller can already be preparing the other buffer, so the
         * View's list address need not match the field being scanned. */
        private = view && view != &ibase->ViewLord && view->LOFCprList &&
            (!view->ViewPort || !GfxLookUp(view->ViewPort));
    }
    Permit();
    return private;
}
