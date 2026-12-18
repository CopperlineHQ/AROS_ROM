/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GFX_PLANAR_H
#define GFX_PLANAR_H

#include <hidd/gfx.h>
#include <utility/tagitem.h>

/* Internal driver extension, published for the lifetime of the display. */
#define DDRV_NativePlanarOps (TAG_USER + 0x100)

/* Header-only flag. It describes the AllocBitMap display origin and does
 * not imply an extended header or an attached object. */
#define NATIVE_DISPLAY_BITMAP_PAD 0x4e50

struct View;
struct ViewPort;
struct BitMap;

struct NativePlanarOps
{
    APTR context;
    ULONG (*prepare)(APTR, struct HIDD_ViewPortData *, struct View *, HIDDT_ModeID);
    void (*scroll)(APTR, struct HIDD_ViewPortData *, struct ViewPort *);
    void (*colors)(APTR, struct HIDD_ViewPortData *, HIDDT_Color *, ULONG, ULONG);
    ULONG (*palette)(APTR, const struct BitMap *, HIDDT_Color *, ULONG);
    BOOL (*fill)(APTR, struct BitMap *, const struct Rectangle *, OOP_Object *);
    BOOL (*template)(APTR, struct BitMap *, struct pHidd_BitMap_PutTemplate *);
    BOOL (*pattern)(APTR, struct BitMap *, struct pHidd_BitMap_PutPattern *);
    BOOL (*copy)(APTR, struct BitMap *, struct BitMap *, WORD, WORD, WORD, WORD,
                 UWORD, UWORD, HIDDT_DrawMode, UBYTE, PLANEPTR);
    UWORD alignment;
    BOOL allocate;
    void (*colors4)(APTR, struct HIDD_ViewPortData *, const UWORD *, ULONG);
};

static inline ULONG planar_bitmap_width(const struct BitMap *bitmap)
{
    ULONG width = (ULONG)bitmap->BytesPerRow << 3;
    if ((bitmap->Flags & BMF_INTERLEAVED) && bitmap->Depth)
        width /= bitmap->Depth;
    return width;
}

#endif
