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

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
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

    /* Leave one drawer inactive while the memory counter changes. Its
     * next activation must not put an earlier reading back on screen. */
    {
        struct Window *win, *other = NULL;
        APTR memory = AllocMem(32768, MEMF_CHIP);
        ULONG lock;
        Delay(100);
        lock = LockIBase(0);
        for (win = screen->FirstWindow; win; win = win->NextWindow)
            if ((win->Flags & WFLG_WBENCHWINDOW) && win->Title &&
                !strcmp((char *)win->Title, "TEST"))
                other = win;
        if (!memory || !other || !other->ScreenTitle || !screen->Title ||
            strcmp((char *)other->ScreenTitle, (char *)screen->Title)) {
            bug("WORKBOOK TITLE FAIL: inactive drawer has stale memory reading\n");
            ++failures;
        }
        UnlockIBase(lock);
        if (memory) FreeMem(memory, 32768);
    }
    UnlockPubScreen(NULL, screen);
    bug("WORKBOOK TITLE TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
