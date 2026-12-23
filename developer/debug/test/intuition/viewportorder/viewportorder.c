/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static ULONG checks, failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    checks++;
    if (!okay)
    {
        failures++;
        bug("VIEWPORT ORDER FAIL: %s\n", what);
    }
}

static struct Screen *open_screen(BOOL behind)
{
    ULONG monitor = (GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;
    return OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Behind, behind,
                          SA_DisplayID, monitor | LORES_KEY,
                          SA_Width, 320, SA_Height, 200, SA_Depth, 2,
                          SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
}

static BOOL displayed(struct Screen *screen)
{
    unsigned int frame;

    /* Screen depth changes are asynchronous. Check the actual Copper
     * list selected for scan-out as well as Intuition's screen order. */
    for (frame = 0; frame < 20; frame++)
    {
        WaitTOF();
        if (IntuitionBase->FirstScreen == screen && screen->ViewPort.DspIns &&
            screen->ViewPort.DspIns->CopLStart &&
            GfxBase->LOFlist == screen->ViewPort.DspIns->CopLStart)
            return TRUE;
    }
    return FALSE;
}

static void check_custom_view(struct View *view, struct Screen *front, struct Screen *back)
{
    struct View custom;

    /* Reuse the prepared viewports in a separate View. Its own first
     * viewport must win even though Intuition has a different front screen. */
    InitView(&custom);
    custom.ViewPort = &back->ViewPort;
    custom.Modes = view->Modes;
    if (MrgCop(&custom) == 0)
    {
        LoadView(&custom);
        WaitTOF();
        WaitTOF();
        check(GfxBase->ActiView == &custom && back->ViewPort.DspIns &&
              GfxBase->LOFlist == back->ViewPort.DspIns->CopLStart,
              "application view uses its own viewport order");
    }
    else
        check(FALSE, "merge application view");

    check(MrgCop(view) == 0, "restore Intuition display order");
    LoadView(view);
    check(displayed(front), "title restored after application view");
}

struct app_viewport
{
    struct ViewPort vp;
    struct RasInfo ri;
    struct BitMap bitmap;
};

static BOOL make_viewport(struct app_viewport *port, struct View *view, BOOL lace)
{
    ULONG monitor = (GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;

    InitVPort(&port->vp);
    port->vp.Modes = lace ? LACE : 0;
    port->vp.DWidth = 320;
    port->vp.DHeight = lace ? 400 : 200;
    port->vp.RasInfo = &port->ri;
    port->ri.BitMap = &port->bitmap;
    InitBitMap(&port->bitmap, 1, 320, port->vp.DHeight);
    port->bitmap.Planes[0] = AllocRaster(320, port->vp.DHeight);
    port->vp.ColorMap = GetColorMap(32);
    if (!port->bitmap.Planes[0] || !port->vp.ColorMap)
        return FALSE;
    port->vp.ColorMap->VPModeID = monitor | port->vp.Modes;
    port->vp.ColorMap->NormalDisplayInfo = FindDisplayInfo(port->vp.ColorMap->VPModeID);
    return MakeVPort(view, &port->vp) == MVP_OK;
}

static void free_viewport(struct app_viewport *port)
{
    FreeVPortCopLists(&port->vp);
    if (port->vp.ColorMap)
        FreeColorMap(port->vp.ColorMap);
    if (port->bitmap.Planes[0])
        FreeRaster(port->bitmap.Planes[0], 320, port->vp.DHeight);
}

static void wait_fields(void)
{
    unsigned int frame;

    for (frame = 0; frame < 10; frame++)
        WaitTOF();
}

/* Uncover a viewport that the driver has to compose again to display, since
 * only one of the two is interlaced. The application's View has to stay. */
static void check_uncovered_viewport(BOOL lacedfront)
{
    struct View *saved = GfxBase->ActiView, view;
    struct app_viewport ports[2] = { 0 }, *front = &ports[0], *rear = &ports[1];

    InitView(&view);
    view.Modes = LACE;
    if (make_viewport(rear, &view, !lacedfront) && make_viewport(front, &view, lacedfront))
    {
        view.ViewPort = &front->vp;
        front->vp.Next = &rear->vp;
        check(MrgCop(&view) == MCOP_OK, "merge application view of two viewports");
        LoadView(&view);
        wait_fields();
        check(GfxBase->ActiView == &view && GfxBase->LOFlist == front->vp.DspIns->CopLStart,
              "front viewport covers the application view");
        front->vp.DyOffset = lacedfront ? 200 : 100;
        ScrollVPort(&front->vp);
        wait_fields();
        check(GfxBase->ActiView == &view, lacedfront ?
              "application view stays when its interlaced viewport uncovers another" :
              "application view stays when its interlaced viewport is uncovered");
        check(rear->vp.DspIns->CopSStart && GfxBase->LOFlist == rear->vp.DspIns->CopLStart &&
              GfxBase->SHFlist == rear->vp.DspIns->CopSStart,
              "uncovered viewport is displayed in both fields");
    }
    else
        check(FALSE, "prepare application viewports");
    LoadView(saved);
    wait_fields();
    free_viewport(front);
    free_viewport(rear);
    FreeCprList(view.LOFCprList);
    FreeCprList(view.SHFCprList);
}

int main(void)
{
    struct Screen *title, *one = NULL, *two = NULL;
    struct ViewPort *first, *second;
    struct View *view;
    ULONG rgb[3];
    BOOL startedEmpty = IntuitionBase->FirstScreen == NULL;

    if (startedEmpty)
    {
        struct Screen *bootScreen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN,
            SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Draggable, FALSE,
            SA_BootScreen, TRUE, SA_Depth, 2, TAG_DONE);
        check(bootScreen && CloseScreen(bootScreen), "close pre-DOS screen");
        check(!IntuitionBase->FirstScreen, "boot screen close leaves no desktop");
        if (IntuitionBase->FirstScreen)
            CloseWorkBench();
    }
    title = open_screen(FALSE);
    check(title && displayed(title), "display title");
    if (!title)
        goto done;
    view = ViewAddress();
    one = open_screen(TRUE);
    check(one != NULL, "open first screen behind title");
    if (!one)
        goto done;
    /* PREY takes the first viewport from ActiView after each open. */
    first = GfxBase->ActiView->ViewPort;
    check(first == &one->ViewPort, "first background screen published first");
    check(displayed(title), "first background screen leaves title on display");
    two = open_screen(TRUE);
    check(two != NULL, "open second screen behind title");
    if (!two)
        goto done;
    second = GfxBase->ActiView->ViewPort;
    check(second == &two->ViewPort, "second background screen published first");
    check(view == GfxBase->ActiView && second == &two->ViewPort &&
          second->Next == &one->ViewPort && one->ViewPort.Next == &title->ViewPort,
          "public chain contains both background screens then the title");
    check(displayed(title), "second background screen leaves title on display");
    check(!RethinkDisplay() && displayed(title), "rethink preserves scan-out");
    check(!MrgCop(view) && displayed(title), "merge preserves scan-out");
    LoadView(NULL);
    LoadView(view);
    check(displayed(title), "restore the title after blanking");
    check_custom_view(view, title, two);
    check_uncovered_viewport(TRUE);
    check_uncovered_viewport(FALSE);
    check(displayed(title), "title restored after uncovering viewports");
    check(CloseScreen(title), "close title");
    title = NULL;
    check(displayed(one), "first background screen becomes visible");
    check(view->ViewPort == &two->ViewPort && two->ViewPort.Next == &one->ViewPort &&
          one->ViewPort.Next != &two->ViewPort, "title removed from public chain");

    /* Never dereference a cached viewport from the closed title. */
    if (first == &one->ViewPort && second == &two->ViewPort)
    {
        SetRGB32(first, 1, ~0UL, 0, 0);
        SetRGB32(second, 1, 0, ~0UL, 0);
        GetRGB32(first->ColorMap, 1, 1, rgb);
        check(rgb[0] == ~0UL && !rgb[1], "first cached palette stays red");
        GetRGB32(second->ColorMap, 1, 1, rgb);
        check(!rgb[0] && rgb[1] == ~0UL, "second cached palette stays green");
    }
    ScreenToFront(two);
    check(displayed(two), "bring second screen forward");
    ScreenToBack(two);
    check(displayed(one), "send second screen back");
    check(view->ViewPort == &two->ViewPort && two->ViewPort.Next == &one->ViewPort,
          "depth changes preserve public order");
    check(CloseScreen(two), "close second screen");
    two = NULL;
    check(view->ViewPort == &one->ViewPort && displayed(one), "remaining viewport");

    if (startedEmpty)
    {
        struct Screen *wb;

        /* Quiet CD boot starts without a desktop. The last CloseScreen
         * must restore one before the next command walks FirstScreen. */
        check(one->NextScreen == NULL, "no desktop while a custom screen remains");
        check(CloseScreen(one), "close last custom screen");
        one = NULL;
        wb = IntuitionBase->FirstScreen;
        check(wb && (wb->Flags & SCREENTYPE) == WBENCHSCREEN && displayed(wb),
              "last custom screen restores Workbench");
        if (wb && (wb->Flags & SCREENTYPE) == WBENCHSCREEN)
            check(CloseWorkBench() && !IntuitionBase->FirstScreen,
                  "explicit Workbench close leaves the screen list empty");
    }

done:
    if (two) CloseScreen(two);
    if (one) CloseScreen(one);
    if (title) CloseScreen(title);
    bug("VIEWPORT ORDER TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? 20 : 0;
}
