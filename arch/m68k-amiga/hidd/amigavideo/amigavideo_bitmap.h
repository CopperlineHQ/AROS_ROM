/*
    Copyright  1995-2026, The AROS Development Team. All rights reserved.
*/

#ifndef _AMIGABITMAP_H
#define _AMIGABITMAP_H

#include <graphics/modeid.h>
#include "amigavideo_intern.h"

#define IID_Hidd_BitMap_AmigaVideo "hidd.bitmap.amigavideo"

enum
{
    aoHidd_BitMap_AmigaVideo_Drawable,

    num_Hidd_BitMap_AmigaVideo_Attrs
};

#define aHidd_BitMap_AmigaVideo_Drawable    (__IHidd_BitMap_AmigaVideo + aoHidd_BitMap_AmigaVideo_Drawable)

#define IS_BM_ATTR(attr, idx) ( ( (idx) = (attr) - __IHidd_Attr) < num_Hidd_BitMap_Attrs)
#define IS_AmigaVideoBM_ATTR(attr, idx) ( ( (idx) = (attr) - __IHidd_BitMap_AmigaVideo) < num_Hidd_BitMap_AmigaVideo_Attrs)


/* This structure is used as instance data for the bitmap class.
*/

struct amigabm_data
{
    /* display composition data ... */
    struct Node                 node;
    struct CopList              *bmcl;
    struct CopList              *bmucl;
    struct copper2data          copld;
    struct copper2data          copsd;
    IPTR                        modeid;
    ULONG                       bmuclsize; /* user copperlist total size in bytes */

    UBYTE                       res; // 0 = lores, 1 = hires, 2 = shres
    BYTE                        sprite_res;
    UBYTE                       interlace;
    UBYTE                       fmode_bpl; // 0, 1, 2 = 16, 32, 64 bit fetches; set with the DMA window below
    WORD                        modulopre, modulo;
    UWORD                       ddfstrt, ddfstop;
    UWORD                       use_colors;

    UWORD                       bplcon3;

    UBYTE                       *palette;
    struct ViewPort             *viewport;
    UBYTE                       bploffsets[8];

    /* old stuff.. */
    struct BitMap               *pbm;
    struct BitMap               *displayed_pbm;
    LONG                        plane_offset;
    struct BitMap               *frame_header;
    BOOL                        track_planes; /* ScrollVPort has flipped the displayed planes. */
    WORD                        width;
    WORD                        height;
    WORD                        viewportheight;
    UWORD                       bytesperrow;
    UBYTE                       depth;
    UBYTE                       planebuf_size;
    WORD                        topedge, leftedge;
    WORD                        diwstartx, diwstarty;
    WORD                        align;
    WORD                        displaywidth;
    WORD                        displayheight;
    /* pixel read/write cache */
    ULONG                       pixelcacheoffset;
    UBYTE                       pixelcache[32];
    ULONG                       writemask;
    /* flags */
    BOOL                        disp;               /* displayable ? */
    BOOL                        vis;                /* visible ? */
    BOOL                        moved;              /* pending copper position update */
    BOOL                        rebuilt;            /* copper program not composed yet */
    BOOL                        bitmap_changed;     /* pending copper plane update */
    BOOL                        bitmap_set_in_place;/* MakeVPort rebuild not needed */
    BOOL                        defer_palette;      /* allow the player to stage its planes */
    BOOL                        palette_changed;    /* pending copper palette update */
};

/* The distance to the next screen is already in display lines.
 * Only convert source rows when calculating the full viewport span. */
static inline LONG viewportLines(const struct amigabm_data *bm)
{
    return (bm->modeid & LORESSDBL_KEY) ? 2L * bm->viewportheight : bm->viewportheight;
}

/* Keep a 16x16 multiply on the 68000 instead of a 32-bit libgcc call.
 * Treating bit 15 of the unsigned stride as a sign subtracts 65536 per
 * row; add that back when set. This also preserves negative coordinates. */
static inline ULONG bitmap_row_offset(WORD y, UWORD stride)
{
    ULONG offset = (LONG)y * (WORD)stride;
    if (stride & 0x8000)
        offset += (ULONG)y << 16;
    return offset;
}

#define BMDATFROMCOPLD(x)    ((struct amigabm_data *)((IPTR)x - (offsetof(struct amigabm_data,copld))))
#define BMDATFROMCOPSD(x)    ((struct amigabm_data *)((IPTR)x - (offsetof(struct amigabm_data,copsd))))

#include "chipset.h"

#endif /* _AMIGABITMAP_H */
