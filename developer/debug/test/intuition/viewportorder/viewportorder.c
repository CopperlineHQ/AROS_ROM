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
