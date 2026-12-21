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
#include <proto/intuition.h>
#include <proto/layers.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <proto/graphics.h>
#include <string.h>

#include "intuition_intern.h"
#include "resident_policy.h"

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

void BuildScreenViewPorts(struct IntuitionBase *IntuitionBase)
{
    /* Screen depth changes leave the public chain in opening order. */
}

/* A two-pixel rail can straddle two adjacent words. */
static void invertRail(UWORD *row, WORD x, UWORD stride, UWORD height)
{
    UWORD mask = 0xc000U >> (x & 15);

    row += x >> 4;
    if ((x & 15) == 15) {
        while (height--) {
            row[0] ^= 1;
            row[1] ^= 0x8000;
            row += stride;
        }
    } else {
        while (height--) {
            *row ^= mask;
            row += stride;
        }
    }
}

/* Complement a two-pixel drag outline on the unlayered screen. The
 * horizontal edges own the corners so each bit changes exactly once. */
BOOL DrawDragFrame(struct RastPort *rp, WORD left, WORD top, WORD right, WORD bottom,
                   struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct BitMap *bm = rp->BitMap;
    UWORD stride, first, last, firstMask, lastMask, height;
    WORD plane, y;

    if (!bm || rp->Layer || rp->DrawMode != COMPLEMENT || rp->AreaPtrn ||
        !(bm->Flags & BMF_STANDARD) || (bm->Flags & BMF_INTERLEAVED) ||
        bm->Depth != 2 || rp->Mask != 0xff || bottom >= bm->Rows ||
        right >= bm->BytesPerRow * 8 || (left >> 4) == (right >> 4))
        return FALSE;
    for (plane = 0; plane < 2; ++plane)
        if (!bm->Planes[plane] || bm->Planes[plane] == (PLANEPTR)-1)
            return FALSE;

    stride = bm->BytesPerRow / 2;
    first = left >> 4;
    last = right >> 4;
    firstMask = 0xffffU >> (left & 15);
    lastMask = 0xffffU << (15 - (right & 15));
    height = bottom - top - 3;
    WaitBlit();
    for (plane = 0; plane < 2; ++plane) {
        UWORD *row = (UWORD *)bm->Planes[plane] + (ULONG)top * stride;
        for (y = 0; y < 4; ++y) {
            UWORD i;
            if (y == 2) {
                invertRail(row, left, stride, height);
                invertRail(row, right - 1, stride, height);
                row += (ULONG)height * stride;
            }
            row[first] ^= firstMask;
            for (i = first + 1; i < last; ++i)
                row[i] ^= 0xffff;
            row[last] ^= lastMask;
            row += stride;
        }
    }
    return TRUE;
}

/* Classic planar displays can blit a complete menu in one operation. */
BOOL UseLayerMenus(struct Screen *screen)
{
    struct BitMap *bm = screen->RastPort.BitMap;

    return bm && (bm->Flags & BMF_STANDARD);
}

/* On a two-plane classic menu the paper and ink masks are complements.
 * Initialize the entire offscreen surface, including its trim, in one pass. */
BOOL DrawMenuBackground(struct Window *win, struct DrawInfo *dri,
                        BOOL bar, struct IntuitionBase *IntuitionBase)
{
    struct RastPort *rp = win->RPort;
    struct BitMap *bm = rp->BitMap;
    UWORD *ink, *paper;
    WORD row, words;
    UWORD right;
    if (rp->Layer || !bm || !(bm->Flags & BMF_STANDARD) ||
        (bm->Flags & BMF_INTERLEAVED) || bm->Depth != 2 || rp->Mask != 0xff ||
        !MENUS_AMIGALOOK(IntuitionBase) || dri->dri_Pens[BARBLOCKPEN] != 2 ||
        dri->dri_Pens[bar ? BARTRIMPEN : BARDETAILPEN] != 1 ||
        win->WScreen->MenuHBorder != 4 || win->WScreen->MenuVBorder != 2 ||
        win->Width < 16 || (win->Width & 15) == 1 ||
        win->Height < 3 || win->Height > bm->Rows ||
        bm->BytesPerRow != ((win->Width + 15) >> 4) * 2)
        return FALSE;

    words = bm->BytesPerRow / 2;
    /* A two-pixel right edge split over two words uses the fallback. */
    right = bar ? 0 : 3U << ((16 - win->Width) & 15);
    ink = (UWORD *)bm->Planes[0];
    paper = (UWORD *)bm->Planes[1];
    for (row = 0; row < win->Height; ++row) {
        BOOL rule = (!bar && !row) || row == win->Height - 1;
        WORD count = words;
        UWORD bits = rule ? 0xffff : 0;
        while (count--) {
            *ink++ = bits;
            *paper++ = ~bits;
        }
        if (!bar && !rule) {
            ink[-words] |= 0xc000;
            paper[-words] &= ~0xc000;
            ink[-1] |= right;
            paper[-1] &= ~right;
        }
    }
    return TRUE;
}

/* Opaque symbols in the classic two-plane menu surface. Each row
 * fits in at most two words. Leave layered or custom images alone. */
BOOL DrawMenuSymbol(struct RastPort *rp, struct DrawInfo *dri,
                    struct Image *im, WORD x, WORD y, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct BitMap *bm = rp->BitMap;
    struct TextFont *font = GfxBase->DefaultFont;
    BOOL key = im == dri->dri_AmigaKey;
    UBYTE *glyph = NULL;
    UWORD width = key ? 14 : 8;
    UWORD shift = x & 15;
    ULONG offset, mask;
    WORD row;

    if (!im || rp->Layer || !bm || !(bm->Flags & BMF_STANDARD) ||
        (bm->Flags & BMF_INTERLEAVED) || bm->Depth != 2 || rp->Mask != 0xff ||
        !MENUS_AMIGALOOK(IntuitionBase) || dri->dri_Pens[BARDETAILPEN] != 1 ||
        dri->dri_Pens[BARBLOCKPEN] != 2 || (!key && im != dri->dri_CheckMark) ||
        im->Width != width || im->Height != width || im->LeftEdge || im->TopEdge ||
        im->NextImage || x < 0 || y < 0 || x + width > bm->BytesPerRow * 8 ||
        y >= bm->Rows)
        return FALSE;
    if (key) {
        ULONG loc;
        if (!font || !font->tf_CharLoc || !font->tf_CharData ||
            font->tf_XSize != 8 || font->tf_YSize != 8 ||
            font->tf_Baseline != 6 || font->tf_CharKern || font->tf_CharSpace ||
            font->tf_LoChar > 'A' || font->tf_HiChar < 'A' ||
            (font->tf_Style & (FSF_COLORFONT | FSF_ITALIC)))
            return FALSE;
        loc = ((ULONG *)font->tf_CharLoc)['A' - font->tf_LoChar];
        if ((loc & 0xffff) != 8 || ((loc >> 16) & 7)) return FALSE;
        glyph = (UBYTE *)font->tf_CharData + (loc >> 19);
    }

    offset = (ULONG)y * bm->BytesPerRow + (x >> 4) * 2;
    mask = ((1UL << width) - 1) << (32 - width - shift);
    WaitBlit();
    /* The keycap of the last entry can extend below the popup. */
    for (row = 0; row < width && y + row < bm->Rows; ++row, offset += bm->BytesPerRow) {
        UWORD *a = (UWORD *)(bm->Planes[0] + offset);
        UWORD *b = (UWORD *)(bm->Planes[1] + offset);
        ULONG ink;
        if (key) {
            /* Round the four corners and shear the font's A as Text does. */
            ink = row == 0 || row == 13 ? 0x1ffe : 0x3fff;
            if (row >= 3 && row < 11)
                ink &= ~((ULONG)glyph[(row - 3) * font->tf_Modulo] << ((row - 2) / 2));
        } else {
            /* The default tick is two parallel strokes, two pixels wide. */
            ink = (3U << (1 + row / 2)) | (row >= 2 ? 0x60 : 0);
        }
        ink <<= 32 - width - shift;
        a[0] = (a[0] & ~(mask >> 16)) | (ink >> 16);
        b[0] = (b[0] & ~(mask >> 16)) | ((mask ^ ink) >> 16);
        if ((UWORD)mask) {
            a[1] = (a[1] & ~mask) | ink;
            b[1] = (b[1] & ~mask) | (mask ^ ink);
        }
    }
    return TRUE;
}

/* The private menu bitmap is not layered. Stamp aligned, fixed-width
 * glyphs straight into its two planes instead of allocating and blitting
 * a temporary template for every label and shortcut. */
BOOL DrawMenuText(struct RastPort *rp, CONST_STRPTR text, WORD len,
                  WORD x, WORD y, UBYTE pen, struct IntuitionBase *IntuitionBase)
{
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct BitMap *bm = rp->BitMap;
    struct TextFont *font = rp->Font;
    UWORD shift = x & 15;
    ULONG offset;
    WORD i;

    if (rp->Layer || !bm || !(bm->Flags & BMF_STANDARD) ||
        (bm->Flags & BMF_INTERLEAVED) || bm->Depth != 2 || rp->Mask != 0xff ||
        !font || !font->tf_CharData || !font->tf_CharLoc || font->tf_XSize != 8 || font->tf_YSize != 8 ||
        font->tf_CharKern || font->tf_CharSpace || rp->TxSpacing ||
        rp->AlgoStyle || (font->tf_Style & FSF_COLORFONT) ||
        len <= 0 || x < 0 || y < 0 || y + 8 > bm->Rows ||
        x + 8 * len > bm->BytesPerRow * 8 || pen > 3)
        return FALSE;
    for (i = 0; i < len; ++i) {
        UBYTE ch = text[i];
        ULONG loc;
        if (ch < font->tf_LoChar || ch > font->tf_HiChar)
            return FALSE;
        loc = ((ULONG *)font->tf_CharLoc)[ch - font->tf_LoChar];
        if ((loc & 0xffff) != 8 || ((loc >> 16) & 7))
            return FALSE;
    }

    offset = (ULONG)y * bm->BytesPerRow + (x >> 4) * 2;
    WaitBlit();
    for (i = 0; i < len; ++i) {
        ULONG loc = ((ULONG *)font->tf_CharLoc)[(UBYTE)text[i] - font->tf_LoChar];
        UBYTE *glyph = (UBYTE *)font->tf_CharData + (loc >> 19);
        UBYTE *a = bm->Planes[0] + offset;
        UBYTE *b = bm->Planes[1] + offset;
        WORD row;
        /* Most labels use pen 1. Each glyph fits in one word or spans
         * two adjacent words. Never touch the next word at a row end. */
        if (pen == 1) {
            if (shift <= 8) {
                for (row = 0; row < 8; ++row) {
                    UWORD bits = (UWORD)*glyph << (8 - shift);
                    *(UWORD *)a |= bits;
                    *(UWORD *)b &= ~bits;
                    glyph += font->tf_Modulo;
                    a += bm->BytesPerRow;
                    b += bm->BytesPerRow;
                }
            } else {
                for (row = 0; row < 8; ++row) {
                    ULONG bits = (ULONG)*glyph << (24 - shift);
                    *(ULONG *)a |= bits;
                    *(ULONG *)b &= ~bits;
                    glyph += font->tf_Modulo;
                    a += bm->BytesPerRow;
                    b += bm->BytesPerRow;
                }
            }
        } else {
            for (row = 0; row < 8; ++row) {
                ULONG bits = (ULONG)*glyph << (24 - shift);
                UWORD *lo = (UWORD *)a;
                UWORD *hi = (UWORD *)b;
                if (pen & 1) *lo |= bits >> 16; else *lo &= ~(bits >> 16);
                if (pen & 2) *hi |= bits >> 16; else *hi &= ~(bits >> 16);
                if ((UWORD)bits) {
                    if (pen & 1) lo[1] |= bits; else lo[1] &= ~bits;
                    if (pen & 2) hi[1] |= bits; else hi[1] &= ~bits;
                }
                glyph += font->tf_Modulo;
                a += bm->BytesPerRow;
                b += bm->BytesPerRow;
            }
        }
        if (shift >= 8) offset += 2;
        shift ^= 8;
    }
    Move(rp, x + 8 * len, y + rp->TxBaseline);
    return TRUE;
}

struct FocusHook
{
    struct Hook hook;
    WORD slot;  /* -1 recolours a strip, otherwise copy this button. */
    WORD x, y;
};

/* A standard four-colour frame differs only in the fill pen and the
 * highlights on the system buttons. Update its fill in place, preserving
 * the black/white title, bevels and scroll patterns. Layers supplies the
 * correct bitmap and clip coordinates, including smart-refresh storage. */
static AROS_UFH3(void, focusFill,
    AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(struct RastPort *, rp, A2),
    AROS_UFHA(struct BackFillMessage *, msg, A1))
{
    AROS_USERFUNC_INIT

    struct BitMap *bm = rp->BitMap;
    struct Rectangle *r = &msg->Bounds;
    struct Window *w = hook->h_Data;
    struct FocusHook *focus = (struct FocusHook *)hook;
    UWORD stride, edge, end;
    WORD first, last, x;
    ULONG fill, offset;

    if (!w || !bm || !(bm->Flags & BMF_STANDARD) || bm->Depth != 2 ||
        !bm->Planes[0] || !bm->Planes[1] || r->MinX < 0 || r->MinY < 0 ||
        r->MaxX >= bm->BytesPerRow * 8 || r->MaxY >= bm->Rows) {
        hook->h_Data = NULL;
        return;
    }
    /* Grey (00) and blue (11) are the only colours where both bits
     * agree. Black text and white bevels must never disappear. */
    fill = (w->Flags & WFLG_WINDOWACTIVE) ? ~0UL : 0;
    first = r->MinX >> 4;
    last = r->MaxX >> 4;
    stride = bm->BytesPerRow;
    offset = (ULONG)(UWORD)r->MinY * stride + first * 2;
    edge = 0xffffU >> (r->MinX & 15);
    end = 0xffffU << (15 - (r->MaxX & 15));
    for (x = first; x <= last; ++x, offset += 2) {
        UBYTE *a = bm->Planes[0] + offset;
        UBYTE *b = bm->Planes[1] + offset;
        WORD count = r->MaxY - r->MinY;

        if (focus->slot >= 0) {
            /* A blit can expose a whole row of the first plane before
             * the second plane reaches the beam. Write each pair of
             * words together, including clipped button edges. */
            struct BitMap *images = IS(w->WScreen)->FocusImages;
            WORD row = focus->slot * 11 + msg->OffsetY - focus->y;
            WORD bit = msg->OffsetX - focus->x + 16 * x - r->MinX;
            const ULONG *lo = (const ULONG *)images->Planes[0] + row;
            const ULONG *hi = (const ULONG *)images->Planes[1] + row;
            UWORD shift = (16 - bit) & 31;

            if (x == last) edge &= end;
            do {
                UWORD l = (*lo >> shift) | (*lo << ((32 - shift) & 31));
                UWORD h = (*hi >> shift) | (*hi << ((32 - shift) & 31));
                UWORD oldA = *(UWORD *)a, oldB = *(UWORD *)b;
                l = (oldA & ~edge) | (l & edge);
                h = (oldB & ~edge) | (h & edge);
                if ((l ^ oldA) | (h ^ oldB)) {
                    *(UWORD *)a = l;
                    *(UWORD *)b = h;
                }
                ++lo;
                ++hi;
                a += stride;
                b += stride;
            } while (count--);
            edge = 0xffff;
        } else if (x != first && x + 1 < last) {
            /* Process two whole words at a time between clipped edges. */
            do {
                ULONG lo = *(ULONG *)a, hi = *(ULONG *)b;
                ULONG mask = (lo ^ fill) & (hi ^ fill);
                if (mask) {
                    *(ULONG *)a = lo ^ mask;
                    *(ULONG *)b = hi ^ mask;
                }
                a += stride;
                b += stride;
            } while (count--);
            ++x;
            offset += 2;
        } else {
            if (x == last) edge &= end;
            do {
                UWORD lo = *(UWORD *)a, hi = *(UWORD *)b;
                UWORD mask = (lo ^ fill) & (hi ^ fill) & edge;
                if (mask) {
                    *(UWORD *)a = lo ^ mask;
                    *(UWORD *)b = hi ^ mask;
                }
                a += stride;
                b += stride;
            } while (count--);
            edge = 0xffff;
        }
    }

    AROS_USERFUNC_EXIT
}

/* A stock scrollbar only changes its fill colour. Leave custom
 * renderers, labels and images to the regular gadget refresh. */
static BOOL standardScrollGadget(struct Window *w, struct Gadget *g)
{
    UWORD type = g->GadgetType & GTYP_GTYPEMASK;
    UWORD propFlags = AUTOKNOB | PROPNEWLOOK | PROPBORDERLESS;

    if (g->GadgetText) return FALSE;
    if (type == GTYP_BOOLGADGET) {
        struct Image *im = g->GadgetRender;
        struct SysIData *data;
        if (!(g->Activation & GACT_RIGHTBORDER) || !(g->Flags & GFLG_GADGIMAGE) ||
            !im || g->SelectRender != im || im->Depth != CUSTOMIMAGEDEPTH ||
            !OCLASS(im)->cl_ID || strcmp(OCLASS(im)->cl_ID, SYSICLASS) ||
            im->LeftEdge || im->TopEdge || im->NextImage ||
            im->Width != g->Width || im->Height != g->Height ||
            g->Width != w->BorderRight || !(g->Flags & GFLG_RELRIGHT) ||
            g->LeftEdge != 1 - w->BorderRight)
            return FALSE;
        data = INST_DATA(OCLASS(im), im);
        return (data->type == UPIMAGE || data->type == DOWNIMAGE) &&
               data->dri == (struct DrawInfo *)&IS(w->WScreen)->DInfo;
    }

    if (type == GTYP_CUSTOMGADGET) {
        if (!(w->Flags & WFLG_WBENCHWINDOW) || !OCLASS(g)->cl_ID ||
            strcmp(OCLASS(g)->cl_ID, PROPGCLASS) ||
            ((struct PropGData *)INST_DATA(OCLASS(g), g))->DisplayHook)
            return FALSE;
    } else if (type != GTYP_PROPGADGET || !(g->Activation & GACT_RIGHTBORDER)) {
        return FALSE;
    }
    return g->SpecialInfo &&
        (((struct PropInfo *)g->SpecialInfo)->Flags & propFlags) == propFlags;
}

static BOOL standardFrame(struct Window *w, BOOL first, struct IntuitionBase *IntuitionBase)
{
    struct IntScreen *s = IS(w->WScreen);
    struct BitMap *bm = w->BorderRPort->BitMap;
    struct Gadget *g;
    UWORD *pens = s->DInfo.dri_Pens;

    if (!bm || !(bm->Flags & BMF_STANDARD) || bm->Depth != 2 ||
        (w->Flags & (WFLG_GIMMEZEROZERO | WFLG_TOOLBOX | WFLG_SUPER_BITMAP)) ||
        OCLASS(s->WinDecorObj) != GetPrivIBase(IntuitionBase)->WinDecorClass ||
        FRAME_SIZE(IntuitionBase) != FRAMESIZE_THIN ||
        pens[BACKGROUNDPEN] != 0 || pens[FILLPEN] != 3 ||
        pens[TEXTPEN] != 1 || pens[FILLTEXTPEN] != 1 ||
        pens[SHINEPEN] != 2 || pens[SHADOWPEN] != 1 ||
        w->BorderTop != 11 || w->Width < 70 ||
        w->Height <= w->BorderTop + w->BorderBottom)
        return FALSE;

    if (SYSGAD(w, SIZEGAD) &&
        (w->BorderRight != 18 || w->BorderBottom > 10 || w->Height <= w->BorderTop + 10))
        return FALSE;
    if (SYSGAD(w, ICONIFYGAD) &&
        (!SYSGAD(w, ZOOMGAD) || !SYSGAD(w, DEPTHGAD) || w->Width < 94))
        return FALSE;
    for (g = w->FirstGadget; g; g = g->NextGadget) {
        if (!(g->Activation & (GACT_TOPBORDER | GACT_LEFTBORDER | GACT_RIGHTBORDER |
                               GACT_BOTTOMBORDER | GACT_BORDERSNIFF)))
            continue;
        if (g->Flags & (GFLG_DISABLED | GFLG_SELECTED)) return FALSE;
        if (g == (struct Gadget *)SYSGAD(w, DRAGBAR)) continue;
        if (g == (struct Gadget *)SYSGAD(w, DEPTHGAD) ||
            g == (struct Gadget *)SYSGAD(w, ZOOMGAD) ||
            g == (struct Gadget *)SYSGAD(w, SIZEGAD) ||
            g == (struct Gadget *)SYSGAD(w, ICONIFYGAD) ||
            g == (struct Gadget *)SYSGAD(w, CLOSEGAD)) {
            BOOL size = g == (struct Gadget *)SYSGAD(w, SIZEGAD);
            BOOL close = g == (struct Gadget *)SYSGAD(w, CLOSEGAD);
            struct Image *im = g->GadgetRender;

            if (!im || im->Depth != CUSTOMIMAGEDEPTH || !OCLASS(im)->cl_ID ||
                strcmp(OCLASS(im)->cl_ID, SYSICLASS) ||
                im->Width != g->Width || im->Height != g->Height ||
                im->LeftEdge || im->TopEdge || im->NextImage ||
                g->Width != (size ? 18 : close ? 20 : 24) ||
                g->Height != (size ? 10 : 11))
                return FALSE;
            continue;
        }
        if (first || !standardScrollGadget(w, g)) return FALSE;
    }
    return TRUE;
}

BOOL RefreshFocusFrame(struct Window *w, struct IntuitionBase *IntuitionBase)
{
    struct IntScreen *s = IS(w->WScreen);
    struct GfxBase *GfxBase = GetPrivIBase(IntuitionBase)->GfxBase;
    struct LayersBase *LayersBase = GetPrivIBase(IntuitionBase)->LayersBase;
    struct RastPort *rp = w->BorderRPort;
    struct FocusHook focus = {
        .hook = { .h_Entry = (HOOKFUNC)focusFill, .h_Data = w }, .slot = -1
    };
    WORD right = w->Width - w->BorderRight, bottom = w->Height - w->BorderBottom;
    struct Rectangle strips[] = {
        {0, 0, w->Width - 1, w->BorderTop - 1},
        {right, w->BorderTop, w->Width - 1, bottom - 1},
        {0, w->BorderTop, w->BorderLeft - 1, bottom - 1},
        {0, bottom, w->Width - 1, w->Height - 1}
    };
    BOOL active = (w->Flags & WFLG_WINDOWACTIVE) != 0;
    int i;
    BOOL first = !(IW(w)->specialflags & SPFLAG_FRAMEPAINTED);

    if (!standardFrame(w, first, IntuitionBase)) return FALSE;
    /* Share the decorator's normal and inactive images across all
     * windows on this screen. Ten word-aligned slots take 880 bytes
     * of pixel data, allocated only when a system button is present. */
    for (i = DEPTHGAD; i <= ICONIFYGAD; ++i) {
        struct Gadget *g = (struct Gadget *)SYSGAD(w, i);
        WORD slot = i * 2 + active;
        if (!g) continue;
        if (!s->FocusImages) {
            s->FocusImages = AllocBitMap(32, 2 * (ICONIFYGAD + 1) * 11, 2, BMF_CLEAR, NULL);
            if (!s->FocusImages) return FALSE;
            if (!(s->FocusImages->Flags & BMF_STANDARD) ||
                s->FocusImages->BytesPerRow != 4) {
                FreeBitMap(s->FocusImages);
                s->FocusImages = NULL;
                return FALSE;
            }
        }
        if (!(s->FocusValid & (1 << slot))) {
            struct RastPort temp;
            struct BitMap tile;
            ULONG offset = slot * 11 * s->FocusImages->BytesPerRow;

            /* The decorator uses x == 0 and y == 0 to join corner bevels.
             * Give each slot its own origin, as in the actual window. */
            InitBitMap(&tile, 2, 32, 11);
            tile.Planes[0] = s->FocusImages->Planes[0] + offset;
            tile.Planes[1] = s->FocusImages->Planes[1] + offset;
            InitRastPort(&temp);
            temp.BitMap = &tile;
            DrawImageState(&temp, g->GadgetRender, i != CLOSEGAD,
                i == SIZEGAD, active ? IDS_NORMAL : IDS_INACTIVENORMAL,
                (struct DrawInfo *)&s->DInfo);
            s->FocusValid |= 1 << slot;
        }
    }
    WaitBlit();
    if (!first) {
        if (SYSGAD(w, CLOSEGAD)) strips[0].MinX += 20;
        if (SYSGAD(w, DEPTHGAD)) strips[0].MaxX -= 24;
        if (SYSGAD(w, ZOOMGAD)) strips[0].MaxX -= 24;
        if (SYSGAD(w, ICONIFYGAD)) strips[0].MaxX -= 24;
        if (SYSGAD(w, SIZEGAD)) {
            /* The Shell reserves the resize button in the right border
             * only. Its bottom border is shorter than the button. */
            strips[1].MaxY = w->Height - 10 - 1;
            strips[3].MaxX = right - 1;
        }
        DoHookClipRects(&focus.hook, rp, &strips[0]);
    }

    /* Finish the title row before moving down the sides of the frame. */
    for (i = ICONIFYGAD; i >= DEPTHGAD; --i) {
        struct Gadget *g = (struct Gadget *)SYSGAD(w, i);
        WORD x, y;
        if (!g) continue;
        x = g->LeftEdge + ((g->Flags & GFLG_RELRIGHT) ? w->Width - 1 : 0);
        y = g->TopEdge + ((g->Flags & GFLG_RELBOTTOM) ? w->Height - 1 : 0);
        struct Rectangle rect = { x, y, x + g->Width - 1, y + g->Height - 1 };
        focus.slot = i * 2 + active;
        focus.x = x - (i != CLOSEGAD);
        focus.y = y - (i == SIZEGAD);
        DoHookClipRects(&focus.hook, rp, &rect);
    }
    if (!first) {
        focus.slot = -1;
        for (i = 1; i < 4; ++i)
            if (strips[i].MinX <= strips[i].MaxX && strips[i].MinY <= strips[i].MaxY)
                DoHookClipRects(&focus.hook, rp, &strips[i]);
    }
    return focus.hook.h_Data != NULL;
}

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
