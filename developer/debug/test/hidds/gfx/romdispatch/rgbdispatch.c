/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run on a fresh Amiga ROM boot. Exercise the global converter registry
 * through real bitmap methods and restore the callbacks before exiting. */
#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/oop.h>

#define ARGB vHidd_StdPixFmt_ARGB32
#define BGRA vHidd_StdPixFmt_BGRA32
#define RGB16 vHidd_StdPixFmt_RGB16
#define INVALID ((HIDDT_RGBConversionFunction)-1)

static ULONG failures;

static void check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("RGB DISPATCH FAIL: %s\n", what);
        ++failures;
    }
}

static ULONG override(APTR src, ULONG smod, HIDDT_StdPixFmt sfmt,
                      APTR dst, ULONG dmod, HIDDT_StdPixFmt dfmt,
                      UWORD width, UWORD height)
{
    if (sfmt != ARGB || dfmt != RGB16 || width != 1 || height != 1)
        return FALSE;
    *(UWORD *)dst = 0x1234;
    return TRUE;
}

static void pixel(OOP_Object *bm, HIDDT_StdPixFmt source, HIDDT_StdPixFmt format,
                  ULONG expected)
{
    HIDDT_PixelFormat from = { .stdpixfmt = source, .flags = PF_GRAPHTYPE(TrueColor, Chunky),
        .bytes_per_pixel = 4, .size = 32, .depth = 32 };
    HIDDT_PixelFormat to = { .stdpixfmt = format, .flags = PF_GRAPHTYPE(TrueColor, Chunky) };
    ULONG input = 0xffff0000, output = 0;
    APTR src = &input, dst = &output;
    ULONG bytes = format == RGB16 ? 2 : 4;
    to.bytes_per_pixel = bytes;
    to.depth = to.size = bytes * 8;
    HIDD_BM_ConvertPixels(bm, &src, &from, 4, &dst, &to, bytes, 1, 1, NULL);
    check(output == expected && src == (UBYTE *)&input + 4 &&
          dst == (UBYTE *)&output + bytes, "pixel value and pointer advancement");
}

/* Leave no fragment large enough for a new row. Existing overrides must
 * still be replaceable and a failed first write must leave the ROM entry. */
static void pressure(OOP_Object *bm, HIDDT_RGBConversionFunction original)
{
    static struct { APTR ptr; ULONG size; } held[128];
    ULONG n = 0, largest;
    HIDDT_RGBConversionFunction first, current, restored;

    Forbid();
    while ((largest = AvailMem(MEMF_LARGEST)) >= 64 && n < 128)
    {
        APTR ptr = AllocMem(largest, MEMF_NO_EXPUNGE);
        if (!ptr)
            break;
        held[n].ptr = ptr;
        held[n++].size = largest;
    }
    first = HIDD_BM_SetRGBConversionFunction(bm, BGRA, ARGB, NULL);
    if (first != INVALID)
        HIDD_BM_SetRGBConversionFunction(bm, BGRA, ARGB, first);
    current = HIDD_BM_SetRGBConversionFunction(bm, ARGB, RGB16, override);
    restored = HIDD_BM_SetRGBConversionFunction(bm, ARGB, RGB16, original);
    while (n)
    {
        --n;
        FreeMem(held[n].ptr, held[n].size);
    }
    Permit();
    check(largest < 64, "fragment memory");
    /* A ROM with preallocated storage can also complete the change. */
    check(first != NULL, "return the old converter or report failure");
    bug("RGB DISPATCH: first write under pressure %s\n",
        first == INVALID ? "rejected" : "restored");
    check(current == original && restored == override, "reuse writable row");
    pixel(bm, BGRA, ARGB, 0x0000ffff);
}

static void expand16(OOP_Object *bm)
{
    HIDDT_PixelFormat from = { .stdpixfmt = RGB16, .flags = PF_GRAPHTYPE(TrueColor, Chunky),
        .bytes_per_pixel = 2, .size = 16, .depth = 16 };
    HIDDT_PixelFormat to = { .stdpixfmt = ARGB, .flags = PF_GRAPHTYPE(TrueColor, Chunky),
        .bytes_per_pixel = 4, .size = 32, .depth = 32 };
    UWORD input = 0xf800;
    ULONG output = 0;
    APTR src = &input, dst = &output;
    HIDD_BM_ConvertPixels(bm, &src, &from, 2, &dst, &to, 4, 1, 1, NULL);
    check(output == 0xfff80000 && src == (UBYTE *)&input + 2 &&
          dst == (UBYTE *)&output + 4, "RGB16 expansion");
}

static void replace(OOP_Object *bm)
{
    HIDDT_RGBConversionFunction original, other;

    pixel(bm, ARGB, RGB16, 0xf8000000);
    pixel(bm, ARGB, BGRA, 0x0000ffff);
    expand16(bm);
    check(HIDD_BM_SetRGBConversionFunction(bm, vHidd_StdPixFmt_Native, RGB16, override)
          == INVALID, "invalid source");
    check(HIDD_BM_SetRGBConversionFunction(bm, ARGB, vHidd_StdPixFmt_LUT8, override)
          == INVALID, "invalid destination");
    original = HIDD_BM_SetRGBConversionFunction(bm, ARGB, RGB16, override);
    check(original && original != INVALID, "replace built-in converter");
    if (original == INVALID)
        return;
    pixel(bm, ARGB, RGB16, 0x12340000);
    pixel(bm, ARGB, BGRA, 0x0000ffff);
    check(HIDD_BM_SetRGBConversionFunction(bm, ARGB, RGB16, NULL) == override,
          "unregister converter");
    check(!HIDD_BM_SetRGBConversionFunction(bm, ARGB, RGB16, original),
          "restore built-in converter");
    pixel(bm, ARGB, RGB16, 0xf8000000);
    pressure(bm, original);

    other = HIDD_BM_SetRGBConversionFunction(bm, vHidd_StdPixFmt_RGB24, BGRA, override);
    check(!other, "install on empty source row");
    if (other != INVALID)
        check(HIDD_BM_SetRGBConversionFunction(bm, vHidd_StdPixFmt_RGB24, BGRA, other)
              == override, "restore empty row");
}

int main(void)
{
    struct Library *gfx = OpenLibrary("gfx.hidd", 0);
    if (!gfx)
        return RETURN_FAIL;
    ULONG baseSize = gfx->lib_NegSize + gfx->lib_PosSize;
    check(baseSize <= 640, "resident base exceeds 640 bytes");
    CloseLibrary(gfx);
    struct BitMap *bitmap = AllocBitMap(1, 1, 16, 0, NULL);
    if (bitmap && IS_HIDD_BM(bitmap) && HIDD_BM_OBJ(bitmap))
        replace(HIDD_BM_OBJ(bitmap));
    else
        check(FALSE, "allocate HIDD bitmap");
    if (bitmap)
        FreeBitMap(bitmap);
    bug("RGB DISPATCH TEST: %lu bytes, %lu failures\n", baseSize, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
