/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Boot from a quiet scratch disk. Keep more windows open than there
 * are resource buckets, then close windows out of insertion order. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/intuition.h>

#define COUNT 40

static struct Window *windows[COUNT];

static BOOL moved(WORD dx)
{
    unsigned i, tick;
    for (i = 0; i < COUNT; ++i)
        if (windows[i])
            MoveWindow(windows[i], dx, 0);

    for (tick = 0; tick < 100; ++tick)
    {
        ULONG key = LockIBase(0);
        for (i = 0; i < COUNT; ++i)
            if (windows[i] && windows[i]->LeftEdge != 32 * (i % 8) + (dx > 0 ? 2 : 0))
                break;
        UnlockIBase(key);
        if (i == COUNT)
            return TRUE;
        Delay(1);
    }
    return FALSE;
}

int main(void)
{
    ULONG i, pass, opened = 0;
    struct Library *base = (struct Library *)IntuitionBase;
    ULONG resident = base->lib_NegSize + base->lib_PosSize;
    BOOL ok = resident <= 3200;
    struct Screen *screen = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200,
        SA_Depth, 1, SA_Quiet, TRUE, TAG_DONE);
    if (!screen)
        return RETURN_FAIL;

    for (pass = 0; pass < 2; ++pass)
    {
        for (i = 0; i < COUNT; ++i)
        {
            if (windows[i])
                continue;
            windows[i] = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
                WA_Left, 32 * (i % 8), WA_Top, 16 + 32 * (i / 8),
                WA_Width, 24, WA_Height, 20, WA_Borderless, TRUE,
                WA_SimpleRefresh, TRUE, TAG_DONE);
            if (!windows[i])
            {
                ok = FALSE;
                goto cleanup;
            }
            ++opened;
        }
        if (!moved(2))
        {
            ok = FALSE;
            break;
        }
        for (i = pass; i < COUNT; i += 2)
        {
            CloseWindow(windows[i]);
            windows[i] = NULL;
        }
        if (!moved(-2))
        {
            ok = FALSE;
            break;
        }
    }
cleanup:
    for (i = 0; i < COUNT; ++i)
        if (windows[i])
            CloseWindow(windows[i]);
    if (!CloseScreen(screen))
        ok = FALSE;
    bug("WINDOW REGISTRY TEST: %lu resident bytes, %lu opens, %s\n",
        resident, opened, ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
