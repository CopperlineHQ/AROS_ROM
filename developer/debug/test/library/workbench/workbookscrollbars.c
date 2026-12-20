/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Boot on TEST before LoadWB. An empty drawer must lay out its scrollbars
    even when no icons have been inserted. Exercise the resize path too.
*/
#include <aros/debug.h>
#include <dos/dos.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <string.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("WORKBOOK SCROLL FAIL: %s\n", what);
        ++failures;
    }
}

static struct Window *find_drawer(struct Screen *s)
{
    struct Window *w;
    ULONG lock = LockIBase(0);
    for (w = s->FirstWindow; w; w = w->NextWindow)
        if ((w->Flags & WFLG_WBENCHWINDOW) && w->Title &&
            !strcmp((const char *)w->Title, "TEST"))
            break;
    UnlockIBase(lock);
    return w;
}

static void check_drawer(struct Window *w)
{
    struct Gadget *g, *size = NULL, *h = NULL, *v = NULL;
    ULONG lock = LockIBase(0);

    for (g = w->FirstGadget; g; g = g->NextGadget) {
        if (g->GadgetType & GTYP_SYSGADGET) {
            if ((g->GadgetType & GTYP_SYSTYPEMASK) == GTYP_SIZING)
                size = g;
        } else if (g->Activation & GACT_BOTTOMBORDER) {
            h = g;
        } else if (g->Activation & GACT_RIGHTBORDER) {
            v = g;
        }
    }

    check(size && h && v, "drawer has a resize gadget and both scrollbars");
    if (size && h && v) {
        WORD left = size->LeftEdge, top = size->TopEdge;
        WORD hx = h->LeftEdge, hy = h->TopEdge;
        WORD vx = v->LeftEdge, vy = v->TopEdge;
        WORD width = h->Width, height = v->Height;

        if (size->Flags & GFLG_RELRIGHT) left += w->Width - 1;
        if (size->Flags & GFLG_RELBOTTOM) top += w->Height - 1;
        if (h->Flags & GFLG_RELWIDTH) width += w->Width;
        if (v->Flags & GFLG_RELHEIGHT) height += w->Height;
        if (h->Flags & GFLG_RELBOTTOM) hy += w->Height - 1;
        if (v->Flags & GFLG_RELRIGHT) vx += w->Width - 1;
        check(w->BorderRight == size->Width && w->BorderBottom == size->Height,
              "both borders fit the resize gadget");
        check(h->Height > 0 && hy > top && hy + h->Height < w->Height &&
              hx == w->BorderLeft && hx + width == left,
              "horizontal scrollbar fits the bottom border and meets the corner");
        check(v->Width > 0 && vx >= left + 2 && vx + v->Width <= w->Width - 2 &&
              vx - left == w->Width - (vx + v->Width),
              "vertical scrollbar has matching side margins");
        check(vy == w->BorderTop && vy + height == top,
              "vertical scrollbar meets the corner");
    }
    UnlockIBase(lock);
}

int main(void)
{
    struct Screen *screen;
    struct Window *drawer = NULL;
    unsigned tick;

    if (!StartWorkbench(0, NULL))
        return RETURN_FAIL;
    Delay(100);
    screen = LockPubScreen(NULL);
    if (!screen)
        return RETURN_FAIL;

    check(OpenWorkbenchObjectA("TEST:", NULL), "open test volume");
    for (tick = 0; tick < 100 && !drawer; ++tick) {
        Delay(1);
        drawer = find_drawer(screen);
    }
    check(drawer != NULL, "test drawer appeared");
    if (drawer) {
        WORD oldWidth = drawer->Width;
        Delay(40);
        check_drawer(drawer);
        SizeWindow(drawer, -40, -20);
        Delay(40);
        check(drawer->Width != oldWidth, "drawer resized");
        check_drawer(drawer);
    }
    UnlockPubScreen(NULL, screen);
    bug("WORKBOOK SCROLL TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
