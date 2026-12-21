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
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <workbench/workbench.h>
#include <string.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("WORKBOOK SCROLL FAIL: %s\n", what);
        ++failures;
    }
}

static struct Window *find_drawer(struct Screen *s, CONST_STRPTR title)
{
    struct Window *w;
    ULONG lock = LockIBase(0);
    for (w = s->FirstWindow; w; w = w->NextWindow)
        if ((w->Flags & WFLG_WBENCHWINDOW) && w->Title &&
            !strcmp((const char *)w->Title, title))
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
        if (w->BorderRight == 18 && w->BorderBottom == 10) {
            check(vx - left == 3 && v->Width == 12,
                  "vertical thumb has three-pixel margins");
            check(hy - top == 2 && h->Height == 6,
                  "space separates the horizontal thumb from the frame");
        }
    }
    UnlockIBase(lock);
}

/* A tiny planar .info fixture in native Amiga disk format. */
static BOOL write_icon(CONST_STRPTR path, WORD x, WORD y)
{
    struct DiskObject icon = { 0 };
    struct Image image = { 0 };
    UWORD bits = 0xffff;
    BPTR file = Open(path, MODE_NEWFILE);
    BOOL ok;

    if (!file) return FALSE;
    icon.do_Magic = WB_DISKMAGIC;
    icon.do_Version = WB_DISKVERSION;
    icon.do_Type = WBTOOL;
    icon.do_CurrentX = x;
    icon.do_CurrentY = y;
    icon.do_Gadget.Flags = GFLG_GADGIMAGE;
    icon.do_Gadget.Width = image.Width = 16;
    icon.do_Gadget.Height = image.Height = 1;
    icon.do_Gadget.GadgetRender = (APTR)1;
    image.Depth = image.PlanePick = 1;
    image.ImageData = (UWORD *)1;
    ok = Write(file, &icon, sizeof(icon)) == sizeof(icon) &&
         Write(file, &image, sizeof(image)) == sizeof(image) &&
         Write(file, &bits, sizeof(bits)) == sizeof(bits);
    Close(file);
    return ok;
}

/* With icons beyond both edges, shrinking the drawer causes Intuition to
 * repaint the old icon area before Workbook has processed IDCMP_NEWSIZE. */
static void check_clipping(struct Screen *screen)
{
    BPTR dir = CreateDir("RAM:FrameTest");
    struct Window *w = NULL;
    struct DrawInfo *di;
    unsigned tick;
    BOOL saved = FALSE;

    check(dir != BNULL, "create test drawer");
    if (!dir) return;
    UnLock(dir);
    saved = write_icon("RAM:FrameTest/First.info", 0, 0) &&
            write_icon("RAM:FrameTest/Last.info", 220, 130);
    check(saved, "create a positioned icon");
    if (OpenWorkbenchObjectA("RAM:FrameTest", NULL))
        for (tick = 0; tick < 100 && !w; ++tick) {
            Delay(1);
            w = find_drawer(screen, "FrameTest");
        }
    check(w != NULL, "open populated drawer");
    if (w) {
        Delay(50);
        /* A marker between the icons detects a clear even if all the
         * icons look the same once the redraw has finished. */
        SetAPen(w->RPort, 3);
        WritePixel(w->RPort, 70, 40);
        SizeWindow(w, 155 - w->Width, 100 - w->Height);
        Delay(50);
        check(w->Width == 155 && w->Height == 100, "shrink populated drawer");
        check(ReadPixel(w->RPort, 70, 40) == 3, "retain the unchanged area when shrinking");
        di = GetScreenDrawInfo(screen);
        check(di != NULL, "get screen pens");
        if (di) {
            WORD x = w->Width - w->BorderRight, y = w->Height - w->BorderBottom;
            check(ReadPixel(w->RPort, x, 35) == di->dri_Pens[SHINEPEN] &&
                  ReadPixel(w->RPort, w->Width - 1, 35) == di->dri_Pens[SHADOWPEN],
                  "shrinking preserves both sides of the right frame");
            check(ReadPixel(w->RPort, 35, y) == di->dri_Pens[SHINEPEN] &&
                  ReadPixel(w->RPort, 35, w->Height - 1) == di->dri_Pens[SHADOWPEN],
                  "shrinking preserves both sides of the bottom frame");
            FreeScreenDrawInfo(screen, di);
        }
        SizeWindow(w, 300 - w->Width, 185 - w->Height);
        Delay(60);
        check(ReadPixel(w->RPort, 70, 40) == 3, "retain the unchanged area when growing");
        {
            BOOL ink = FALSE;
            WORD x, y;
            for (y = 140; y < 158; ++y)
                for (x = 224; x < 264; ++x)
                    if (ReadPixel(w->RPort, x, y) == 1) ink = TRUE;
            check(ink, "reveal icon outside the original viewport");
        }
    }
    if (w) CloseWorkbenchObjectA("RAM:FrameTest", NULL);
    DeleteFile("RAM:FrameTest/First.info");
    DeleteFile("RAM:FrameTest/Last.info");
    DeleteFile("RAM:FrameTest");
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
        drawer = find_drawer(screen, "TEST");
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
    check_clipping(screen);
    UnlockPubScreen(NULL, screen);
    bug("WORKBOOK SCROLL TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
