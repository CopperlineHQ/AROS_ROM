/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run before opening any interlaced screen. Check the native mode catalog
    and start the display worker by opening the first interlaced viewport.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("INTERLACE WORKER FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL worker_exists(void)
{
    BOOL exists;

    Forbid();
    exists = FindTask("AmigaVideo display housekeeper") != NULL;
    Permit();
    return exists;
}

static void catalog(void)
{
    ULONG mode = INVALID_ID;
    ULONG count = 0;

    while ((mode = NextDisplayInfo(mode)) != INVALID_ID)
    {
        struct DimensionInfo dims;
        ULONG id = mode & MONITOR_ID_MASK;

        if (id != PAL_MONITOR_ID && id != NTSC_MONITOR_ID)
            continue;
        if (++count > 64)
        {
            check(FALSE, "terminate native mode enumeration");
            return;
        }

        if (GetDisplayInfoData(NULL, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode))
            bug("NATIVE MODE %08lx %ldx%ld %u\n", (unsigned long)mode,
                (long)dims.Nominal.MaxX - dims.Nominal.MinX + 1,
                (long)dims.Nominal.MaxY - dims.Nominal.MinY + 1, (unsigned)dims.MaxDepth);
        else
            bug("NATIVE MODE %08lx without dimensions\n", (unsigned long)mode);
    }

    check(count > 0, "enumerate the chipset modes");
}

static struct Screen *open_screen(ULONG mode, ULONG height)
{
    return OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
                          SA_Width, 320, SA_Height, height, SA_Depth, 2,
                          SA_DisplayID, mode, TAG_DONE);
}

int main(void)
{
    struct Screen *normal = open_screen(PAL_MONITOR_ID | LORES_KEY, 200);
    struct Screen *lace = NULL;

    catalog();
    if (!check(normal != NULL, "open a non-interlaced native screen"))
        goto cleanup;

    check(!worker_exists(), "non-interlaced display keeps the worker dormant");
    lace = open_screen(PAL_MONITOR_ID | LORESLACE_KEY, 400);
    if (!check(lace != NULL, "open an interlaced native screen"))
        goto cleanup;

    WaitTOF();
    check(worker_exists(), "the interlaced viewport starts the display worker");
    check(GetVPModeID(&lace->ViewPort) == (PAL_MONITOR_ID | LORESLACE_KEY),
          "the requested interlaced mode remains active");
    ScreenToFront(normal);
    ScreenToFront(lace);
    check(MakeScreen(lace) == 0 && RethinkDisplay() == 0, "rebuild the interlaced display");
    SetAPen(&lace->RastPort, 1);
    RectFill(&lace->RastPort, 5, 5, 40, 40);
    WaitBlit();
    check(ReadPixel(&lace->RastPort, 10, 10) == 1, "render into the interlaced screen");

cleanup:
    if (lace)
        CloseScreen(lace);
    if (normal)
        CloseScreen(normal);
    bug("INTERLACE WORKER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
