/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Classic NewScreen dimensions describe the bitmap, not the display mode.
*/

#include <aros/debug.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static ULONG checks, failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    checks++;
    if (!okay)
    {
        failures++;
        bug("LEGACY SCREEN FAIL: %s\n", what);
    }
}

static ULONG monitor(void)
{
    return (GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;
}

static void inspect(struct Screen *screen, WORD width, WORD height,
    UWORD depth, ULONG mode)
{
    check(screen != NULL, "open screen with bitmap larger than nominal mode");
    if (!screen)
        return;

    check(screen->Width == width && screen->Height == height,
        "preserve requested virtual screen dimensions");
    check(GetVPModeID(&screen->ViewPort) == mode,
        "select mode from ViewModes rather than bitmap dimensions");
    check(GetBitMapAttr(screen->RastPort.BitMap, BMA_DEPTH) == depth,
        "preserve requested bitmap depth");
    check(GetBitMapAttr(screen->RastPort.BitMap, BMA_WIDTH) >= width,
        "allocate the complete virtual bitmap");
    SetAPen(&screen->RastPort, 1);
    WritePixel(&screen->RastPort, width - 1, height - 1);
    WaitBlit();
    check(ReadPixel(&screen->RastPort, width - 1, height - 1) == 1,
        "draw at the far edge outside the nominal display");
    CloseScreen(screen);
}

static void classic(WORD width, WORD height, UWORD depth, UWORD modes)
{
    struct NewScreen ns = {0};

    ns.Width = width;
    ns.Height = height;
    ns.Depth = depth;
    ns.BlockPen = 1;
    ns.ViewModes = modes;
    ns.Type = CUSTOMSCREEN;
    inspect(OpenScreen(&ns), width, height, depth, monitor() | modes);
}

int main(void)
{
    struct NewScreen ns = {0};
    struct Screen *screen;
    ULONG error = 0;

    /* The exact 1Klang request, then other classic resolution flags. */
    classic(384, 256, 6, EXTRA_HALFBRITE);
    classic(384, 64, 6, HAM);
    classic(384, 64, 2, 0);
    classic(800, 64, 2, HIRES);
    classic(384, 600, 2, LACE);

    /* Explicit mode selection must win over conflicting legacy ViewModes. */
    ns.Width = 384;
    ns.Height = 64;
    ns.Depth = 6;
    ns.ViewModes = HIRES | LACE;
    ns.Type = CUSTOMSCREEN;
    screen = OpenScreenTags(&ns,
        SA_DisplayID, monitor() | EXTRAHALFBRITE_KEY,
        SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    inspect(screen, 384, 64, 6, monitor() | EXTRAHALFBRITE_KEY);

    screen = OpenScreenTags(NULL,
        SA_DisplayID, 0x12345678UL, SA_Width, 384, SA_Height, 64,
        SA_Depth, 2, SA_ErrorCode, (IPTR)&error, TAG_DONE);
    check(screen == NULL, "reject an invalid explicit display mode");
    if (screen)
        CloseScreen(screen);

    ns.Depth = 9;
    ns.ViewModes = 0;
    screen = OpenScreen(&ns);
    check(screen == NULL, "reject unsupported classic depth");
    if (screen)
        CloseScreen(screen);

    ns.Depth = -1;
    screen = OpenScreen(&ns);
    check(screen == NULL, "reject a negative classic depth");
    if (screen)
        CloseScreen(screen);

    bug("LEGACY SCREEN TEST: %lu failures, %lu checks\n",
        (unsigned long)failures, (unsigned long)checks);
    return failures ? 20 : 0;
}
