/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <graphics/sprite.h>
#include <hidd/amigavideo.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#include "intuition_intern.h"

void InitDefaultPreferences(struct Preferences *prefs)
{
    prefs->ViewInitX = STANDARD_VIEW_X;
    prefs->ViewInitY = STANDARD_VIEW_Y;
}

ULONG FindLegacyScreenMode(const struct NewScreen *screen,
    struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct DimensionInfo dimensions;
    DisplayInfoHandle info;
    ULONG mode = screen->ViewModes &
        (HIRES | SUPERHIRES | LACE | HAM | EXTRA_HALFBRITE | DUALPF | PFBA);

    /* A classic screen may scroll beyond its display. Its bitmap dimensions
     * must not promote the resolution or exclude a 320-wide HAM/EHB mode. */
    if (mode & SUPERHIRES)
        mode |= HIRES;
    mode |= (GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;
    info = FindDisplayInfo(mode);
    if (screen->Depth <= 0 || !info || ModeNotAvailable(mode) ||
        !GetDisplayInfoData(info, (APTR)&dimensions, sizeof(dimensions),
            DTAG_DIMS, mode) || screen->Depth > dimensions.MaxDepth)
        return INVALID_ID;

    return mode;
}

void PreparePointerSprite(struct ExtSprite *sprite, struct BitMap *bitmap,
    BOOL legacy, IPTR width, struct IntuitionBase *IntuitionBase)
{
    /* Keep eligible caller-owned DMA data alongside the converted bitmap
     * for applications which change pixels and control words in place. */
    if (legacy && width == 16 && (TypeOfMem(bitmap) & MEMF_CHIP))
        sprite->es_SimpleSprite.posctldata = (UWORD *)bitmap;
}

BOOL SetDisplayPointerShape(OOP_Object *display,
    struct SharedPointer *pointer, struct BitMap *bitmap,
    struct IntuitionBase *IntuitionBase)
{
    struct Library *OOPBase = GetPrivIBase(IntuitionBase)->OOPBase;
    OOP_AttrBase HiddDisplayAttrBase = GetPrivIBase(IntuitionBase)->HiddDisplayAttrBase;
    OOP_MethodID HiddDisplayBase = GetPrivIBase(IntuitionBase)->ib_HiddDisplayBase;

    if (pointer->sprite->es_SimpleSprite.posctldata)
    {
        OOP_Object *gfx = NULL;

        OOP_GetAttr(display, aHidd_Display_GfxHidd, (IPTR *)&gfx);
        if (gfx && OOP_OCLASS(gfx) == OOP_FindClass(CLID_Hidd_Gfx_AmigaVideo))
        {
            OOP_MethodID HiddAmigaGfxBase = OOP_GetMethodID(IID_Hidd_AmigaGfx, 0);

            if (HIDD_AMIGAGFX_SetClassicCursorData(gfx,
                pointer->sprite->es_SimpleSprite.posctldata,
                pointer->sprite->es_SimpleSprite.height,
                pointer->xoffset, pointer->yoffset))
                return TRUE;
        }
    }

    return HIDD_Display_SetCursorShape(display,
        HIDD_BM_OBJ(bitmap), pointer->xoffset, pointer->yoffset);
}
