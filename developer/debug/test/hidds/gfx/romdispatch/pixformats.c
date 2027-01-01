/* Copyright (C) 2026-2027, The AROS Development Team. All rights reserved. */

/* The first lookup of any built-in format must work even when no
 * pixel-format object could be allocated. Exercise the public methods. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/oop.h>

OOP_AttrBase HiddBitMapAttrBase, HiddDisplayAttrBase, HiddPixFmtAttrBase;

static ULONG failures;

static void check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("PIXFORMATS FAIL: %s\n", what);
        failures++;
    }
}

static void exercise(OOP_Object *db, OOP_Object *bm)
{
    static struct { APTR ptr; ULONG size; } held[128];
    OOP_Object *formats[num_Hidd_AllPf];
    ULONG n = 0, largest, i;
    IPTR first = ~(IPTR)0, last = 0;
    struct TagItem lut[] = {
        { aHidd_PixFmt_Depth, 8 }, { aHidd_PixFmt_BitsPerPixel, 8 },
        { aHidd_PixFmt_BytesPerPixel, 1 },
        { aHidd_PixFmt_ColorModel, vHidd_ColorModel_Palette },
        { aHidd_PixFmt_BitMapType, vHidd_BitMapType_Chunky },
        { aHidd_PixFmt_CLUTMask, 0xff }, { aHidd_PixFmt_CLUTShift, 0 },
        { aHidd_PixFmt_RedMask, 0xff0000 }, { aHidd_PixFmt_GreenMask, 0xff00 },
        { aHidd_PixFmt_BlueMask, 0xff }, { TAG_DONE, 0 }
    };

    Forbid();
    while ((largest = AvailMem(MEMF_LARGEST)) >= sizeof(HIDDT_PixelFormat) && n < 128)
    {
        APTR ptr = AllocMem(largest, MEMF_NO_EXPUNGE);
        if (!ptr)
            break;
        held[n].ptr = ptr;
        held[n++].size = largest;
    }
    for (i = 0; i < num_Hidd_AllPf; i++)
        formats[i] = HIDD_DMEnum_GetPixFmt(db, i);
    OOP_Object *match = HIDD_DMEnum_RegisterPixFmt(db, lut);
    while (n)
    {
        --n;
        FreeMem(held[n].ptr, held[n].size);
    }
    Permit();

    check(largest < sizeof(HIDDT_PixelFormat), "exhaust large blocks");
    check(match && match == formats[vHidd_StdPixFmt_LUT8], "recognize LUT8 without a format ID");
    check(!HIDD_DMEnum_GetPixFmt(db, num_Hidd_AllPf), "reject past end");
    for (i = 0; i < num_Hidd_PseudoStdPixFmt; i++)
        check(!formats[i], "reject pseudo-format");
    for (i = num_Hidd_PseudoStdPixFmt; i < num_Hidd_AllPf; i++)
    {
        IPTR id = 0, depth = 0, bytes = 0;
        OOP_Object *obj = formats[i];
        check(obj && obj == HIDD_DMEnum_GetPixFmt(db, i), "stable lookup across memory pressure");
        if (!obj)
            continue;
        if ((IPTR)obj < first)
            first = (IPTR)obj;
        if ((IPTR)obj > last)
            last = (IPTR)obj;
        OOP_GetAttr(obj, aHidd_PixFmt_StdPixFmt, &id);
        OOP_GetAttr(obj, aHidd_PixFmt_Depth, &depth);
        OOP_GetAttr(obj, aHidd_PixFmt_BytesPerPixel, &bytes);
        check(id == i && depth && bytes == ((HIDDT_PixelFormat *)obj)->bytes_per_pixel,
              "dispatch and direct descriptor access agree");
    }

    ULONG span = last - first + sizeof(HIDDT_PixelFormat);
    check(span <= 896, "standard descriptors exceed 896-byte memory budget");
    bug("PIXFORMATS: %lu bytes from first descriptor through last\n", span);

    /* Use the returned objects as pixel descriptors, as drivers do. */
    if (formats[vHidd_StdPixFmt_ARGB32] && formats[vHidd_StdPixFmt_RGB16])
    {
        ULONG pixels[] = { 0xffff0000, 0xff00ff00, 0xff0000ff };
        UWORD result[3] = {0};
        APTR src = pixels, dst = result;
        HIDD_BM_ConvertPixels(bm, &src, (HIDDT_PixelFormat *)formats[vHidd_StdPixFmt_ARGB32], 12,
                              &dst, (HIDDT_PixelFormat *)formats[vHidd_StdPixFmt_RGB16], 6,
                              3, 1, NULL);
        check(result[0] == 0xf800 && result[1] == 0x07e0 && result[2] == 0x001f,
              "convert ARGB to RGB565");
    }
}

int main(void)
{
    struct OOP_ABDescr bases[] = {
        { IID_Hidd_BitMap, &HiddBitMapAttrBase },
        { IID_Hidd_Display, &HiddDisplayAttrBase },
        { IID_Hidd_PixFmt, &HiddPixFmtAttrBase },
        { NULL, NULL }
    };
    if (!OOP_ObtainAttrBases(bases))
        return RETURN_FAIL;
    OOP_Object *display = NULL, *db = NULL;
    struct BitMap *bm = AllocBitMap(8, 8, 16, BMF_CLEAR, NULL);
    if (bm && IS_HIDD_BM(bm) && HIDD_BM_OBJ(bm))
        OOP_GetAttr(HIDD_BM_OBJ(bm), aHidd_BitMap_Display, (IPTR *)&display);
    if (display)
        OOP_GetAttr(display, aHidd_Display_DMEnumerator, (IPTR *)&db);
    check(db != NULL, "obtain standard format database");
    if (db)
        exercise(db, HIDD_BM_OBJ(bm));
    if (bm)
        FreeBitMap(bm);
    OOP_ReleaseAttrBases(bases);
    bug("PIXFORMATS TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
