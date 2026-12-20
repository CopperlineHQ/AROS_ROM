#ifndef DECORSUPPORT_H
#define DECORSUPPORT_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Drawing helpers shared by the decoration and sysimage classes
*/

/* DrawInfo measures pixel dimensions in ticks. In non-interlaced
 * high resolution a row is at least twice as tall as a column is wide. */
static inline BOOL HasTallPixels(const struct DrawInfo *dri)
{
    return dri && dri->dri_Resolution.X &&
           dri->dri_Resolution.Y >= 2 * dri->dri_Resolution.X;
}

UWORD getbgpen(ULONG state, UWORD *pens);
VOID getintframesizes(struct IntuitionBase *IntuitionBase, WORD *xsize, WORD *ysize);
void drawimageframe(struct RastPort *rp, ULONG which, ULONG state, UWORD *pens,
                    WORD left, WORD top, WORD width, WORD height,
                    UWORD frameh, UWORD framev, struct IntuitionBase *IntuitionBase);
void renderimageframe(struct RastPort *rp, ULONG which, ULONG state, UWORD *pens,
                      WORD left, WORD top, WORD width, WORD height,
                      struct IntuitionBase *IntuitionBase);
void draw_thick_line(Class *cl, struct RastPort *rport,
                     LONG x1, LONG y1, LONG x2, LONG y2,
                     UWORD thickness);
void getarrowspacing(LONG width, LONG height, UWORD *hspacing, UWORD *vspacing);
void drawarrowimage(struct RastPort *rp, ULONG which, UWORD pen,
                    LONG left, LONG top, LONG width, LONG height,
                    struct IntuitionBase *IntuitionBase);
void drawdepthwindows(struct RastPort *rp, UWORD *pens, ULONG state, BOOL screenimage,
                      LONG left, LONG top, LONG width, LONG height,
                      struct IntuitionBase *IntuitionBase);
IPTR decor_om_new(Class *cl, Object *obj, struct opSet *msg, Tag userbuffertag);
IPTR decor_om_get(Class *cl, Object *obj, struct opGet *msg, Tag userbuffertag, Tag truecoloronlytag);

#endif /* DECORSUPPORT_H */
