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
#include <proto/intuition.h>
#include <string.h>

#include "intuition_intern.h"
#include "resident_policy.h"

/* Intuition uses hires, interlaced pointer units on chipset displays.
 * Both caller-owned planes and managed planar bitmaps need conversion.
 * Chunky display drivers already use their own pixel coordinates. */
static BOOL planarScreen(const struct Screen *screen)
{
    const struct BitMap *bm = screen ? screen->RastPort.BitMap : NULL;
    return bm && (!IS_HIDD_BM(bm) || (bm->Flags & BMF_STANDARD));
}

UWORD int_MouseScaleX(const struct Screen *screen)
{
    return planarScreen(screen) && !(screen->ViewPort.Modes & (HIRES | SUPERHIRES)) ? 2 : 1;
}

UWORD int_MouseScaleY(const struct Screen *screen)
{
    return planarScreen(screen) && !(screen->ViewPort.Modes & LACE) ? 2 : 1;
}

struct ClassicPointerSprite
{
    struct ExtSprite sprite;
    HIDDT_Color colors[4];
    UWORD data[];
};

/* Amiga Intuition publishes the newest viewport first, even when the
 * screen opens behind another one. FirstScreen retains display order. */
void AddScreenViewPort(struct Screen *screen, struct IntuitionBase *IntuitionBase)
{
    screen->ViewPort.Next = IntuitionBase->ViewLord.ViewPort;
    IntuitionBase->ViewLord.ViewPort = &screen->ViewPort;
}

void RemoveScreenViewPort(struct Screen *screen, struct IntuitionBase *IntuitionBase)
{
    struct ViewPort **link = &IntuitionBase->ViewLord.ViewPort;

    while (*link && *link != &screen->ViewPort)
        link = &(*link)->Next;
    if (*link)
        *link = screen->ViewPort.Next;
    screen->ViewPort.Next = NULL;
}

/* The caller may have already drawn the first frame into these planes.
 * Leave normal layer backfill in place for subsequent window damage. */
BOOL ClearScreenOnOpen(const struct NewScreen *screen)
{
    return !(screen->Type & CUSTOMBITMAP);
}

/* Classic CloseScreen opens Workbench when the last screen disappears.
 * This also applies to a quiet CD boot that never opened a desktop. */
void RestoreDefaultScreen(struct IntuitionBase *IntuitionBase)
{
    OpenWorkBench();
}

void BuildScreenViewPorts(struct IntuitionBase *IntuitionBase)
{
    /* Screen depth changes leave the public chain in opening order. */
}

void InitDefaultPreferences(struct Preferences *prefs)
{
    /* Applications scale relative input by the advertised tick count.
     * Start with the classic linear response, including large movements. */
    prefs->PointerTicks = 1;
    prefs->EnableCLI &= ~MOUSE_ACCEL;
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

struct ExtSprite *AllocNativePointerSprite(const UWORD *data, IPTR width,
    IPTR height, struct IntuitionBase *IntuitionBase)
{
    struct ClassicPointerSprite *pointer;

    /* Keep caller-owned Chip RAM sprites on the established live-data path. */
    if (width != 16 || height <= 0 || height > 32 ||
        !OpenResource(DEFERRED_RESIDENT_RESOURCE) || (TypeOfMem(data) & MEMF_CHIP))
        return NULL;

    pointer = AllocVec(sizeof(*pointer) + (height + 2) * 2 * sizeof(UWORD),
                       MEMF_PUBLIC | MEMF_CLEAR);
    if (!pointer)
        return NULL;

    pointer->sprite.es_wordwidth = 1;
    pointer->sprite.es_SimpleSprite.height = height;
    pointer->sprite.es_SimpleSprite.posctldata = pointer->data;
    memcpy(pointer->data + 2, data + 2, height * 2 * sizeof(UWORD));
    GetClassicPointerColors(pointer->colors, IntuitionBase);
    return &pointer->sprite;
}

BOOL SetDisplayPointerShape(OOP_Object *display,
    struct SharedPointer *pointer, struct BitMap *bitmap,
    struct IntuitionBase *IntuitionBase)
{
    struct Library *OOPBase = GetPrivIBase(IntuitionBase)->OOPBase;
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    OOP_AttrBase HiddDisplayAttrBase = GetPrivIBase(IntuitionBase)->HiddDisplayAttrBase;
    OOP_MethodID HiddDisplayBase = GetPrivIBase(IntuitionBase)->ib_HiddDisplayBase;
    OOP_MethodID HiddBitMapBase = GetPrivIBase(IntuitionBase)->ib_HiddBitMapBase;

    if (pointer->sprite->es_SimpleSprite.posctldata)
    {
        OOP_Object *gfx = NULL;

        OOP_GetAttr(display, aHidd_Display_GfxHidd, (IPTR *)&gfx);
        if (gfx && OOP_OCLASS(gfx) == OOP_FindClass(CLID_Hidd_Gfx_AmigaVideo))
        {
            OOP_MethodID HiddAmigaGfxBase = OOP_GetMethodID(IID_Hidd_AmigaGfx, 0);

            if (!bitmap)
            {
                if (HIDD_AMIGAGFX_SetClassicCursorImage(gfx,
                    pointer->sprite->es_SimpleSprite.posctldata + 2,
                    pointer->sprite->es_SimpleSprite.height,
                    pointer->xoffset, pointer->yoffset))
                    return TRUE;
            }
            else if (HIDD_AMIGAGFX_SetClassicCursorData(gfx,
                     pointer->sprite->es_SimpleSprite.posctldata,
                     pointer->sprite->es_SimpleSprite.height,
                     pointer->xoffset, pointer->yoffset))
                return TRUE;
        }
    }

    if (!bitmap)
    {
        struct ClassicPointerSprite *classic = (struct ClassicPointerSprite *)pointer->sprite;
        struct TagItem tags[] =
        {
            { SPRITEA_OldDataFormat, TRUE },
            { SPRITEA_Width, 16 },
            { SPRITEA_OutputHeight, classic->sprite.es_SimpleSprite.height },
            { TAG_DONE, 0 }
        };
        struct ExtSprite *converted = AllocSpriteDataA((struct BitMap *)classic->data, tags);

        if (!converted)
            return FALSE;
        bitmap = converted->es_BitMap;
        converted->es_BitMap = NULL;
        FreeSpriteData(converted);
        HIDD_BM_SetColors(HIDD_BM_OBJ(bitmap), classic->colors, 0, 4);
        classic->sprite.es_BitMap = bitmap;
        classic->sprite.es_SimpleSprite.posctldata = NULL;
    }

    return HIDD_Display_SetCursorShape(display,
        HIDD_BM_OBJ(bitmap), pointer->xoffset, pointer->yoffset);
}
