/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run before LoadWB on the stock four-colour Workbench screen. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/workbench.h>
#include <string.h>

static BOOL write_file(CONST_STRPTR path, APTR data, LONG size)
{
    BPTR file = Open(path, MODE_NEWFILE);
    if (!file)
        return FALSE;
    BOOL ok = Write(file, data, size) == size;
    return Close(file) && ok;
}

static BOOL setup(void)
{
    /* Classic drawer at (30,30), scrolled to (-100,-20). */
    static UBYTE drawer[134] = {
        [0] = 0xe3, 0x10, 0, 1, [48] = WBDRAWER, [69] = 1,
        [79] = 30, 0, 30, 2, 8, 0, 145,
        [126] = 0xff, 0xff, 0xff, 0x9c, 0xff, 0xff, 0xff, 0xec
    };
    /* Solid pen 3 at (-89,-17), hence (+11,+3) within the drawer. */
    static UBYTE tool[98 + 2 * 16 * 12] = {
        [0] = 0xe3, 0x10, 0, 1, [13] = 96, 0, 16, 0, GFLG_GADGIMAGE,
        [25] = 1, [48] = WBTOOL,
        [58] = 0xff, 0xff, 0xff, 0xa7, 0xff, 0xff, 0xff, 0xef,
        [83] = 96, 0, 16, 0, 2, [91] = 1, 3
    };
    BPTR lock = CreateDir("RAM:LayoutProbe");
    if (!lock)
        return FALSE;
    UnLock(lock);
    memset(tool + 98, 0xff, sizeof(tool) - 98);
    return write_file("RAM:LayoutProbe.info", drawer, sizeof(drawer)) &&
        write_file("RAM:LayoutProbe/Tool.info", tool, sizeof(tool));
}

int main(void)
{
    struct Screen *screen;
    BOOL placed = FALSE;

    if (!setup() || !StartWorkbench(0, NULL))
        return RETURN_FAIL;
    Delay(100);
    screen = LockPubScreen(NULL);
    if (!screen)
        return RETURN_FAIL;
    if (OpenWorkbenchObjectA("RAM:LayoutProbe", NULL)) {
        Delay(100);
        struct Window *win = screen->FirstWindow;
        if (win && win->Title && !strcmp(win->Title, "LayoutProbe")) {
            LONG x = win->BorderLeft, y = win->BorderTop;
            placed = ReadPixel(win->RPort, x + 5, y + 9) == 0 &&
                     ReadPixel(win->RPort, x + 14, y + 9) == 3 &&
                     ReadPixel(win->RPort, x + 14, y + 1) == 0 &&
                     ReadPixel(win->RPort, x + 14, y + 18) == 3;
        }
    }
    bug("DRAWER ORIGIN: %s\n", placed ? "pass" : "FAIL");
    UnlockPubScreen(NULL, screen);
    return placed ? RETURN_OK : RETURN_FAIL;
}
