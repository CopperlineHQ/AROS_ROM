/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check that native scan-out uses chipset composition. The software display
    still has its own compositor.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/modeid.h>
#include <hidd/gfx.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/oop.h>

OOP_AttrBase HiddBitMapAttrBase;
OOP_AttrBase HiddDisplayAttrBase;
static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("NATIVE COMPOSITOR FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL find_compositor(struct BitMap *bitmap, OOP_Object **compositor)
{
    OOP_Object *display = NULL;

    if (!bitmap || !IS_HIDD_BM(bitmap))
        return FALSE;
    OOP_GetAttr(HIDD_BM_OBJ(bitmap), aHidd_BitMap_Display, (IPTR *)&display);
    if (!display)
        return FALSE;
    OOP_GetAttr(display, aHidd_Display_Compositor, (IPTR *)compositor);
    return TRUE;
}

int main(void)
{
    struct Screen *screen = NULL;
    struct BitMap *offscreen = NULL;
    OOP_Object *compositor = NULL;

    HiddBitMapAttrBase = OOP_ObtainAttrBase(IID_Hidd_BitMap);
    HiddDisplayAttrBase = OOP_ObtainAttrBase(IID_Hidd_Display);
    if (!check(HiddBitMapAttrBase && HiddDisplayAttrBase, "obtain HIDD attributes"))
        goto cleanup;

    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
                            SA_Depth, 2, SA_Width, 320, SA_Height, 200,
                            SA_DisplayID, PAL_MONITOR_ID | LORES_KEY, TAG_DONE);
    if (!check(screen != NULL, "open a native PAL screen"))
        goto cleanup;

    check(OOP_FindClass("hidd.gfx.compositor.amigavideo") == NULL,
          "the chipset composes without a private OOP compositor class");
    check(find_compositor(screen->RastPort.BitMap, &compositor),
          "the screen bitmap has a display");
    check(compositor == NULL, "the native display owns no software compositor");
    SetAPen(&screen->RastPort, 3);
    RectFill(&screen->RastPort, 8, 8, 40, 20);
    WaitBlit();
    check(ReadPixel(&screen->RastPort, 20, 15) == 3, "drawing reaches the native bitmap");
    check(MakeScreen(screen) == 0 && RethinkDisplay() == 0,
          "rebuild and display the native viewport");

    offscreen = AllocBitMap(8, 8, 16, BMF_CLEAR, NULL);
    compositor = NULL;
    check(find_compositor(offscreen, &compositor) && compositor != NULL,
          "the default software display retains its compositor");

cleanup:
    if (offscreen)
        FreeBitMap(offscreen);
    if (screen)
        CloseScreen(screen);
    if (HiddDisplayAttrBase)
        OOP_ReleaseAttrBase(IID_Hidd_Display);
    if (HiddBitMapAttrBase)
        OOP_ReleaseAttrBase(IID_Hidd_BitMap);
    bug("NATIVE COMPOSITOR TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
