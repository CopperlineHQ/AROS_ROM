/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    On a ROM boot using the native hardware cursor, create a private
    software display and check the first cursor framebuffer allocation.
*/

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/oop.h>

OOP_AttrBase HiddBitMapAttrBase, HiddDisplayAttrBase, HiddDMEnumAttrBase;
OOP_AttrBase HiddPixFmtAttrBase, HiddSyncAttrBase;

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("CURSOR CLASS FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

int main(void)
{
    struct BitMap *reference = NULL;
    OOP_Object *base_display = NULL, *gfx = NULL, *display = NULL, *enumerator = NULL;
    OOP_Object *bitmaps[2] = {NULL, NULL};
    OOP_Class *base_bitmap, *chunky;
    IPTR before, first, second, width = 0;
    struct pHidd_DMEnum_NextModeID next = {0};
    struct pHidd_Display_CreateObject create = {0};
    OOP_Object *sync = NULL, *format = NULL;

    struct OOP_ABDescr bases[] = {
        { IID_Hidd_BitMap, &HiddBitMapAttrBase },
        { IID_Hidd_Display, &HiddDisplayAttrBase },
        { IID_Hidd_DMEnum, &HiddDMEnumAttrBase },
        { IID_Hidd_PixFmt, &HiddPixFmtAttrBase },
        { IID_Hidd_Sync, &HiddSyncAttrBase },
        { NULL, NULL }
    };

    if (!check(OOP_ObtainAttrBases(bases), "obtain graphics attribute bases"))
        return RETURN_FAIL;

    struct TagItem sync_tags[] = {
        { aHidd_Sync_HDisp, 64 }, { aHidd_Sync_VDisp, 64 },
        { aHidd_Sync_HTotal, 96 }, { aHidd_Sync_VTotal, 96 },
        { aHidd_Sync_PixelClock, 25000000 },
        { TAG_DONE, 0 }
    };
    struct TagItem pixel_tags[] = {
        { aHidd_PixFmt_Depth, 8 }, { aHidd_PixFmt_BitsPerPixel, 8 },
        { aHidd_PixFmt_BytesPerPixel, 1 },
        { aHidd_PixFmt_ColorModel, vHidd_ColorModel_Palette },
        { aHidd_PixFmt_BitMapType, vHidd_BitMapType_Chunky },
        { aHidd_PixFmt_CLUTMask, 0xff }, { aHidd_PixFmt_CLUTShift, 0 },
        { aHidd_PixFmt_RedMask, 0 }, { aHidd_PixFmt_GreenMask, 0 },
        { aHidd_PixFmt_BlueMask, 0 }, { aHidd_PixFmt_StdPixFmt, vHidd_StdPixFmt_LUT8 },
        { TAG_DONE, 0 }
    };
    struct TagItem mode_tags[] = {
        { aHidd_DMEnum_PixFmtTags, (IPTR)pixel_tags },
        { aHidd_DMEnum_SyncTags, (IPTR)sync_tags },
        { TAG_DONE, 0 }
    };
    struct TagItem display_tags[] = {
        { aHidd_Display_GfxHidd, 0 },
        { aHidd_Display_ModeTags, (IPTR)mode_tags },
        { TAG_DONE, 0 }
    };
    struct TagItem bitmap_tags[] = {
        { aHidd_BitMap_ModeID, 0 }, { aHidd_BitMap_Displayable, TRUE },
        { aHidd_BitMap_ClassPtr, 0 },
        { aHidd_BitMap_Width, 64 }, { aHidd_BitMap_Height, 64 },
        { TAG_DONE, 0 }
    };

    reference = AllocBitMap(8, 8, 16, BMF_CLEAR, NULL);
    if (!check(reference && IS_HIDD_BM(reference), "obtain the default software bitmap"))
        goto cleanup;
    OOP_GetAttr(HIDD_BM_OBJ(reference), aHidd_BitMap_Display, (IPTR *)&base_display);
    if (base_display)
        OOP_GetAttr(base_display, aHidd_Display_GfxHidd, (IPTR *)&gfx);
    if (!check(gfx != NULL, "obtain the default driver"))
        goto cleanup;

    display_tags[0].ti_Data = (IPTR)gfx;
    display = OOP_NewObject(NULL, CLID_Hidd_Display, display_tags);
    if (!check(display != NULL, "create a private display without hardware pointer support"))
        goto cleanup;
    OOP_GetAttr(display, aHidd_Display_DMEnumerator, (IPTR *)&enumerator);
    base_bitmap = OOP_FindClass(CLID_Hidd_BitMap);
    chunky = OOP_FindClass(CLID_Hidd_ChunkyBM);
    if (!check(enumerator && base_bitmap && chunky,
               "find the display mode enumerator and bitmap classes"))
        goto cleanup;

    next.mID = OOP_GetMethodID(IID_Hidd_DMEnum, moHidd_DMEnum_NextModeID);
    next.modeID = vHidd_ModeID_Invalid;
    next.syncPtr = &sync;
    next.pixFmtPtr = &format;
    bitmap_tags[0].ti_Data = OOP_DoMethod(enumerator, (OOP_Msg)&next);
    if (!check(bitmap_tags[0].ti_Data != vHidd_ModeID_Invalid, "obtain the software display mode"))
        goto cleanup;

    create.mID = OOP_GetMethodID(IID_Hidd_Display, moHidd_Display_CreateObject);
    create.cl = base_bitmap;
    bitmap_tags[2].ti_Data = (IPTR)chunky;
    create.attrList = bitmap_tags;

    Forbid();
    before = AvailMem(MEMF_PUBLIC);
    bitmaps[0] = (OOP_Object *)OOP_DoMethod(display, (OOP_Msg)&create);
    first = AvailMem(MEMF_PUBLIC);
    bitmaps[1] = (OOP_Object *)OOP_DoMethod(display, (OOP_Msg)&create);
    second = AvailMem(MEMF_PUBLIC);
    Permit();

    if (!check(bitmaps[0] && bitmaps[1], "create two software-cursor bitmaps"))
        goto cleanup;
    check(OOP_OCLASS(bitmaps[0]) != chunky &&
          OOP_OCLASS(bitmaps[0]) == OOP_OCLASS(bitmaps[1]),
          "both displayable bitmaps use the same cursor wrapper");
    OOP_GetAttr(bitmaps[0], aHidd_BitMap_Width, &width);
    check(width == 64, "the cursor wrapper forwards bitmap queries");

    bug("CURSOR CLASS MEMORY: first %ld bytes, second %ld bytes\n",
        (long)(before - first), (long)(first - second));
    check(before - first >= first - second + 512,
          "only the first software framebuffer allocates the cursor class");

cleanup:
    if (bitmaps[1])
        OOP_DisposeObject(bitmaps[1]);
    if (bitmaps[0])
        OOP_DisposeObject(bitmaps[0]);
    if (display)
        OOP_DisposeObject(display);
    if (reference)
        FreeBitMap(reference);
    OOP_ReleaseAttrBases(bases);
    bug("CURSOR CLASS TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
