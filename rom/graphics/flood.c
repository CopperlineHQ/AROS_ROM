/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/
#include <aros/debug.h>

#include <proto/graphics.h>
#include "gfxfuncsupport.h"
#include "gfxplanar.h"

struct fillinfo {
    struct RastPort *rp;
    struct BitMap *planar;
    struct GfxBase *gfxbase;
    ULONG pen;
    BOOL outline;
    UBYTE *mask;
    ULONG bpr;
    LONG width, height;
    LONG dx, dy;
    ULONG cached_offset;
    UBYTE matching;
    struct Rectangle bounds;
};

/* A single visible clip rectangle can be read directly while we hold
 * the layer lock. Keep translated, clipped or hidden storage on the
 * ReadPixel path unless every coordinate has a simple planar mapping. */
static struct BitMap *direct_bitmap(struct fillinfo *fi)
{
    struct RastPort *rp = fi->rp;
    struct BitMap *bm = rp->BitMap;
    struct Layer *layer = rp->Layer;
    struct Rectangle clip, bounds = {0, 0, fi->width - 1, fi->height - 1};

    if (!bm || !bm->Depth || bm->Depth > 8 || (bm->Flags & BMF_SPECIALFMT) ||
        (IS_HIDD_BM(bm) && !(bm->Flags & BMF_STANDARD)))
        return NULL;

    fi->dx = fi->dy = 0;
    if (layer) {
        struct ClipRect *cr = layer->ClipRect;

        if (!cr || cr->Next || cr->lobs || layer->SuperBitMap ||
            layer->Scroll_X || layer->Scroll_Y)
            return NULL;
        bounds = layer->bounds;
        if (cr->bounds.MinX > bounds.MinX || cr->bounds.MaxX < bounds.MaxX ||
            cr->bounds.MinY > bounds.MinY || cr->bounds.MaxY < bounds.MaxY)
            return NULL;
        fi->dx = bounds.MinX;
        fi->dy = bounds.MinY;
    }
    if (fi->dx < 0 || fi->dy < 0 ||
        fi->dx + fi->width > planar_bitmap_width(bm) ||
        fi->dy + fi->height > bm->Rows ||
        GetRPClipRectangleForRect(rp, &bounds, &clip))
        return NULL;
    return bm;
}

/* Compare eight adjacent pixels with the complete pen at once. The write
 * mask affects painting only. A plane can also be constant zero or one. */
static UBYTE matching_bits(struct BitMap *bm, ULONG offset, ULONG pen)
{
    UBYTE matches = 0xff;

    for (UBYTE d = 0; d < bm->Depth && matches; d++) {
        const UBYTE *plane = bm->Planes[d];
        UBYTE bits = !plane ? 0 : plane == (PLANEPTR)-1 ? 0xff : plane[offset];
        matches &= (pen & (1UL << d)) ? bits : ~bits;
    }
    return (pen >> bm->Depth) ? 0 : matches;
}

/* Return the eligible bits in the source byte containing x. The mask
 * is in layer coordinates, so handle a non-byte-aligned origin separately. */
static UBYTE planar_bits(struct fillinfo *fi, LONG x, LONG y)
{
    struct BitMap *bm = fi->planar;
    ULONG offset = COORD_TO_BYTEIDX(x + fi->dx, y + fi->dy, bm->BytesPerRow);
    if (offset != fi->cached_offset) {
        fi->matching = matching_bits(bm, offset, fi->pen);
        fi->cached_offset = offset;
    }
    return fi->outline ? ~fi->matching : fi->matching;
}

static BOOL fillable(struct fillinfo *fi, LONG x, LONG y)
{
    struct GfxBase *GfxBase = fi->gfxbase;
    if (fi->mask[COORD_TO_BYTEIDX(x, y, fi->bpr)] & XCOORD_TO_MASK(x))
        return FALSE;
    if (fi->planar)
        return (planar_bits(fi, x, y) & XCOORD_TO_MASK(x + fi->dx)) != 0;

    ULONG pixel = ReadPixel(fi->rp, x, y);
    return pixel != ~0UL && (fi->outline ? pixel != fi->pen : pixel == fi->pen);
}

struct span {
    WORD left, right, y;
};

/* Mark a whole run before queuing it. Neighbouring runs can meet through
 * several gaps without adding duplicate work or changing the source. */
static void mark_run(struct fillinfo *fi, LONG x, LONG y, struct span *run)
{
    LONG left = x, right = x;
    UBYTE *row = fi->mask + y * fi->bpr;

    /* Consume entire bytes in the common aligned case. Once a run is
     * known, paint the interior of its mask without revisiting pixels. */
    BOOL aligned = fi->planar && !(fi->dx & 7);
    while (left > 0) {
        if (aligned && !(left & 7) && !row[(left - 1) >> 3] &&
            planar_bits(fi, left - 1, y) == 0xff)
            left -= 8;
        else if (fillable(fi, left - 1, y))
            left--;
        else
            break;
    }
    while (right + 1 < fi->width) {
        if (aligned && (right & 7) == 7 && right + 8 < fi->width &&
            !row[(right + 1) >> 3] && planar_bits(fi, right + 1, y) == 0xff)
            right += 8;
        else if (fillable(fi, right + 1, y))
            right++;
        else
            break;
    }

    LONG first = left >> 3, last = right >> 3;
    UBYTE head = 0xff >> (left & 7);
    UBYTE tail = 0xff << (7 - (right & 7));
    if (first == last)
        row[first] |= head & tail;
    else {
        row[first] |= head;
        for (LONG i = first + 1; i < last; i++)
            row[i] = 0xff;
        row[last] |= tail;
    }
    run->left = left;
    run->right = right;
    run->y = y;
    if (left < fi->bounds.MinX) fi->bounds.MinX = left;
    if (right > fi->bounds.MaxX) fi->bounds.MaxX = right;
    if (y < fi->bounds.MinY) fi->bounds.MinY = y;
    if (y > fi->bounds.MaxY) fi->bounds.MaxY = y;
}

#define STACKSIZE 100

/* The mask already records every visited pixel. If a comb or dither
 * produces more runs than the stack holds, finish by sweeping adjacent
 * rows in both directions. Each new mark consumes a complete horizontal
 * run. A pass without a new mark proves the region is complete. */
static void finish_mask(struct fillinfo *fi)
{
    BOOL changed;
    do {
        changed = FALSE;
        for (LONG dir = 1; dir >= -1; dir -= 2) {
            LONG row = dir > 0 ? fi->bounds.MinY : fi->bounds.MaxY;
            for (; row + dir >= 0 && row + dir < fi->height; row += dir) {
                const UBYTE *from = fi->mask + row * fi->bpr;
                const UBYTE *to = fi->mask + (row + dir) * fi->bpr;
                for (LONG x = fi->bounds.MinX; x <= fi->bounds.MaxX; ++x) {
                    if (!(from[x >> 3] & ~to[x >> 3]))
                        x |= 7;
                    else if ((from[x >> 3] & XCOORD_TO_MASK(x)) && fillable(fi, x, row + dir)) {
                        struct span run;
                        mark_run(fi, x, row + dir, &run);
                        x = run.right;
                        changed = TRUE;
                    }
                }
            }
        }
    } while (changed);
}

static void build_mask(struct fillinfo *fi, WORD x, WORD y)
{
    struct span stack[STACKSIZE];
    ULONG count = 0;

    fi->bounds = (struct Rectangle){x, y, x, y};
    mark_run(fi, x, y, &stack[count++]);
    while (count) {
        struct span run = stack[--count];
        for (LONG dir = -1; dir <= 1; dir += 2) {
            LONG row = run.y + dir;
            if (row < 0 || row >= fi->height)
                continue;
            const UBYTE *visited = fi->mask + row * fi->bpr;
            for (LONG col = run.left; col <= run.right; col++) {
                if (visited[col >> 3] == 0xff)
                    col |= 7;
                else if (fillable(fi, col, row)) {
                    if (count == STACKSIZE) {
                        finish_mask(fi);
                        return;
                    }
                    mark_run(fi, col, row, &stack[count]);
                    col = stack[count++].right;
                }
            }
        }
    }
}

/*****************************************************************************

    NAME */
#include <clib/graphics_protos.h>

        AROS_LH4(BOOL, Flood,

/*  SYNOPSIS */
        AROS_LHA(struct RastPort *, rp, A1),
        AROS_LHA(ULONG            , mode, D2),
        AROS_LHA(WORD             , x, D0),
        AROS_LHA(WORD             , y, D1),

/*  LOCATION */
        struct GfxBase *, GfxBase, 55, Graphics)

/*  FUNCTION
        Flood fill a RastPort.

    INPUTS
        rp   - destination RastPort
        mode - 0: fill adjacent pixels which don't have color of OPen.
               1: fill adjacent pixels which have the same pen as of coordinate x,y.
        x,y  - coordinate to start filling.

    RESULT

    NOTES
        The RastPort must have a TmpRas raster whose size is as large as of
        that of the RastPort.

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

    HISTORY
        23-Dec-26 Finish complex regions after the span stack fills.
        18-Dec-26 Build connected runs in TmpRas and paint with the plane mask.
        27-11-96    digulla automatically created from
                            graphics_lib.fd and clib/graphics_protos.h

*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    struct TmpRas *tmp = rp->TmpRas;
    struct Layer *layer = rp->Layer;
    struct fillinfo fi;
    BOOL success = FALSE;

    if (!tmp || !tmp->RasPtr || tmp->Size <= 0 || !rp->BitMap)
        return FALSE;

    if (layer)
        LockLayerRom(layer);
    fi.width = layer ? layer->Width : GetBitMapAttr(rp->BitMap, BMA_WIDTH);
    fi.height = layer ? layer->Height : GetBitMapAttr(rp->BitMap, BMA_HEIGHT);
    fi.bpr = WIDTH_TO_BYTES(fi.width);
    if (x < 0 || y < 0 || x >= fi.width || y >= fi.height ||
        fi.width > 32767 || fi.height > 32767 || fi.bpr * fi.height > tmp->Size)
        goto done;

    fi.rp = rp;
    fi.gfxbase = GfxBase;
    fi.mask = tmp->RasPtr;
    fi.outline = mode == 0;
    fi.pen = fi.outline ? GetOutlinePen(rp) : ReadPixel(rp, x, y);
    fi.planar = direct_bitmap(&fi);
    fi.cached_offset = ~0UL;
    BltClear(fi.mask, fi.bpr * fi.height, 1);
    WaitBlit();

    if (!fillable(&fi, x, y)) {
        success = TRUE;
        goto done;
    }
    build_mask(&fi, x, y);
    success = TRUE;
    {
        /* Start on a word boundary so the mask remains aligned. BltPattern
         * handles layer translation, write masks, patterns and draw modes. */
        struct Rectangle *r = &fi.bounds;
        WORD left = r->MinX & ~15;
        UBYTE *mask = fi.mask + COORD_TO_BYTEIDX(left, r->MinY, fi.bpr);
        /* Without a pattern INVERSVID would invert the coverage mask
         * itself, writing pixels outside the connected region. */
        UBYTE mode = rp->DrawMode;
        if (!rp->AreaPtrn)
            rp->DrawMode &= ~INVERSVID;
        BltPattern(rp, mask, left, r->MinY, r->MaxX, r->MaxY, fi.bpr);
        rp->DrawMode = mode;
        WaitBlit();
    }
done:
    if (layer)
        UnlockLayerRom(layer);
    return success;

    AROS_LIBFUNC_EXIT
} /* Flood */
