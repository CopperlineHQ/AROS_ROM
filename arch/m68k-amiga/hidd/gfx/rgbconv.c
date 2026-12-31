/*
    Copyright (C) 2013-2026, The AROS Development Team. All rights reserved.
*/

#include <exec/types.h>
#include <hidd/gfx.h>

#include "colorconv/rgbconv_macros.h"
#include "colorconv/rgbconv_rgbswap.h"

#define UNUSED(a,b) static ULONG __attribute__((unused)) convert_ ## a ## _ ## b ## _generic \
    (APTR srcPixels, ULONG srcMod, HIDDT_StdPixFmt srcPixFmt, \
    APTR dstPixels, ULONG dstMod, HIDDT_StdPixFmt dstPixFmt, \
    UWORD width, UWORD height);

UNUSED(RGB16,RGB15)    UNUSED(RGB16,BGR16)    UNUSED(RGB16,BGR15)    /* -- */
UNUSED(RGB16,BGRA32)   UNUSED(RGB16,RGBA32)   UNUSED(RGB16,ABGR32)   UNUSED(RGB16,RGB24)
UNUSED(RGB16,BGR24)    UNUSED(RGB16,RGB16OE)  UNUSED(RGB16,RGB15OE)  UNUSED(RGB16,BGR16OE)
UNUSED(RGB16,BGR15OE)  UNUSED(RGB16,XRGB32)   UNUSED(RGB16,BGRX32)   UNUSED(RGB16,RGBX32)
UNUSED(RGB16,XBGR32)

UNUSED(BGRA32,RGB16)   UNUSED(BGRA32,BGR16)   UNUSED(BGRA32,RGB15)   UNUSED(BGRA32,BGR15)
/* -- */               UNUSED(BGRA32,RGBA32)  UNUSED(BGRA32,ABGR32)  UNUSED(BGRA32,RGB24)
UNUSED(BGRA32,BGR24)   UNUSED(BGRA32,RGB16OE) UNUSED(BGRA32,BGR16OE) UNUSED(BGRA32,RGB15OE)
UNUSED(BGRA32,BGR15OE) UNUSED(BGRA32,XRGB32)  UNUSED(BGRA32,BGRX32)  UNUSED(BGRA32,RGBX32)
UNUSED(BGRA32,XBGR32)

/* -- */               UNUSED(ARGB32,BGR16)   UNUSED(ARGB32,RGB15)   UNUSED(ARGB32,BGR15)
/* -- */               UNUSED(ARGB32,RGBA32)  UNUSED(ARGB32,ABGR32)  UNUSED(ARGB32,RGB24)
UNUSED(ARGB32,BGR24)   UNUSED(ARGB32,RGB16OE) UNUSED(ARGB32,BGR16OE) UNUSED(ARGB32,RGB15OE)
UNUSED(ARGB32,BGR15OE) UNUSED(ARGB32,XRGB32)  UNUSED(ARGB32,BGRX32)  UNUSED(ARGB32,RGBX32)
UNUSED(ARGB32,XBGR32)

#include "colorconv/rgbconv_argb32.h"
#include "colorconv/rgbconv_bgra32.h"
#include "colorconv/rgbconv_rgb16.h"

/* Only three source formats have accelerated conversions on Amiga.
 * All other formats share one empty row. */
const HIDDT_RGBConversionFunction *DefaultRGBConversionRow(ULONG src)
{
    static const HIDDT_RGBConversionFunction argb[NUM_RGB_STDPIXFMT] = {
        [FMT_RGB16 - FIRST_RGB_STDPIXFMT] = convert_ARGB32_RGB16_generic,
        [FMT_BGRA32 - FIRST_RGB_STDPIXFMT] = convert_ARGB32_BGRA32_generic
    };
    static const HIDDT_RGBConversionFunction bgra[NUM_RGB_STDPIXFMT] = {
        [FMT_ARGB32 - FIRST_RGB_STDPIXFMT] = convert_BGRA32_ARGB32_generic
    };
    static const HIDDT_RGBConversionFunction rgb16[NUM_RGB_STDPIXFMT] = {
        [FMT_ARGB32 - FIRST_RGB_STDPIXFMT] = convert_RGB16_ARGB32_generic
    };
    static const HIDDT_RGBConversionFunction empty[NUM_RGB_STDPIXFMT] = { NULL };

    switch (src + FIRST_RGB_STDPIXFMT)
    {
        case FMT_ARGB32: return argb;
        case FMT_BGRA32: return bgra;
        case FMT_RGB16:  return rgb16;
        default:         return empty;
    }
}
