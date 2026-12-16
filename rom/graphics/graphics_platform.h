/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef GRAPHICS_PLATFORM_H
#define GRAPHICS_PLATFORM_H

static inline BOOL DeferSoftwareDisplay(struct GfxBase *GfxBase)
{
    return FALSE;
}

/* Most displays use the public viewport chain in display order. */
struct DisplayOrder
{
    struct ViewPort *first;
};

static inline struct DisplayOrder GetDisplayOrder(struct View *view, struct GfxBase *GfxBase)
{
    struct DisplayOrder order = { view->ViewPort };
    return order;
}

static inline struct ViewPort *NextDisplayViewPort(const struct DisplayOrder *order,
                                                  struct ViewPort *vp)
{
    return vp->Next;
}

#endif
