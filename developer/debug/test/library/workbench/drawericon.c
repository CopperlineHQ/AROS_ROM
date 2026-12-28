/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run before LoadWB on a floppy with no ENV: or ENVARC: assigns. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/icon.h>
#include <workbench/workbench.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("DRAWER ICON FAIL: %s\n", what);
        ++failures;
    }
}

static void check_drawer(unsigned tail)
{
    /* Classic DiskObject and DrawerData followed by optional revision 1
     * flags and view mode. The drawer origin is (-100, 0). */
    static const UBYTE data[140] = {
        [0] = 0xe3, 0x10, 0, 1, [47] = 1, WBDRAWER, [69] = 1,
        [82] = 2, 0x7f, 0, 189, [126] = 0xff, 0xff, 0xff, 0x9c,
        [137] = 1, 0, 2
    };
    BPTR file = Open("RAM:DrawerProbe.info", MODE_NEWFILE);
    struct DiskObject *icon;
    LONG size = 134 + tail;

    if (!file) {
        check(FALSE, "create fixture");
        return;
    }
    check(Write(file, (APTR)data, size) == size, "write fixture");
    Close(file);
    icon = GetDiskObject("RAM:DrawerProbe");
    if (tail == 0 || tail == 6) {
        struct DrawerData *dd = icon ? icon->do_DrawerData : NULL;
        check(dd && dd->dd_NewWindow.Width == 639 && dd->dd_CurrentX == -100,
              tail ? "complete drawer" : "drawer without extension");
        check(dd && dd->dd_Flags == (tail ? 1 : 0) &&
              dd->dd_ViewModes == (tail ? 2 : 0), "drawer view settings");
    } else {
        check(!icon, "reject partial extension");
    }
    if (icon)
        FreeDiskObject(icon);
    DeleteFile("RAM:DrawerProbe.info");
}

int main(void)
{
    check_drawer(6);
    check_drawer(0);
    check_drawer(3);
    check_drawer(5);
    bug("DRAWER ICON: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
