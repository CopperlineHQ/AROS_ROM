/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Boot on a volume named TEST before LoadWB. The title must stay valid
    after the open message is replied and further drawers are opened.
*/
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <string.h>

static BOOL has_title(struct Screen *screen, CONST_STRPTR title)
{
    struct Window *win;
    ULONG lock = LockIBase(0);
    BOOL found = FALSE;

    for (win = screen->FirstWindow; win; win = win->NextWindow)
        if ((win->Flags & WFLG_WBENCHWINDOW) && win->Title &&
            !strcmp((const char *)win->Title, title))
        {
            found = TRUE;
            break;
        }
    UnlockIBase(lock);
    return found;
}

int main(void)
{
    struct Screen *screen;
    unsigned i, tick, failures = 0;
    static const struct {
        STRPTR path;
        CONST_STRPTR title;
    } cases[] = {
        { "TEST:", "TEST" },
        { "RAM:", "RAM Disk" },
        { "RAM:Parent", "Parent" },
        { "RAM:Parent/Child Drawer", "Child Drawer" }
    };
    BPTR parent = CreateDir("RAM:Parent");
    BPTR child = parent ? CreateDir("RAM:Parent/Child Drawer") : BNULL;

    if (child) UnLock(child);
    if (parent) UnLock(parent);
    if (!child || !StartWorkbench(0, NULL))
        return RETURN_FAIL;
    Delay(100);
    screen = LockPubScreen(NULL);
    if (!screen)
        return RETURN_FAIL;

    IPTR before = AvailMem(MEMF_ANY);

    /* Our public screen lock must prevent closure. Intuition still waits
     * for the desktop's hide reply, then asks it to show the windows. */
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        if (CloseWorkBench())
        {
            bug("WORKBOOK TITLE FAIL: closed a locked screen\n");
            return RETURN_FAIL;
        }
        if (!OpenWorkbenchObjectA(cases[i].path, NULL))
        {
            bug("WORKBOOK TITLE FAIL: cannot open %s\n", cases[i].path);
            ++failures;
            continue;
        }
        for (tick = 0; tick < 100 && !has_title(screen, cases[i].title); ++tick)
            Delay(1);
    }
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        if (!has_title(screen, cases[i].title))
        {
            bug("WORKBOOK TITLE FAIL: expected %s for %s\n", cases[i].title, cases[i].path);
            ++failures;
        }

    /* Let the last drawer finish scanning. The four default drawers on
     * a small Amiga must not each retain a full path workspace. */
    Delay(25);
    IPTR cost = before - AvailMem(MEMF_ANY);
    bug("WORKBOOK TITLE: four drawers cost %lu bytes\n", (ULONG)cost);
    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= 1024 * 1024 && cost > 74 * 1024)
        ++failures;
    UnlockPubScreen(NULL, screen);
    bug("WORKBOOK TITLE TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
