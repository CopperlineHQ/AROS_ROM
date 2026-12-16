/* Copyright (C) 2019-2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGAVIDEO_COMPOSITOR_H
#define AMIGAVIDEO_COMPOSITOR_H

struct amigavideo_staticdata;
struct amigabm_data;
struct ViewPort;
struct CopList;
struct View;

struct amigavideo_vpdata
{
    struct CopList *retired_dspins;
    BOOL prepared;
    struct amigavideo_vpdata *display_next;
    struct amigabm_data *bitmap;
    struct ViewPort *viewport;
    BOOL owns_bitmap;
};

void AmigaVideo_InitComposition(struct amigavideo_staticdata *csd);
void AmigaVideo_StopDisplayService(struct amigavideo_staticdata *csd);
void AmigaVideo_Compose(struct amigavideo_staticdata *csd, struct amigavideo_vpdata *viewports,
                        struct ViewPort *first);
void AmigaVideo_MoveBitmap(struct amigavideo_staticdata *csd, struct amigabm_data *bitmap);
void AmigaVideo_PositionBitmap(struct amigavideo_staticdata *csd, struct amigabm_data *bitmap,
                                LONG x, LONG y);

void AmigaVideo_FlushRetiredDspIns(struct amigavideo_staticdata *csd);
ULONG AmigaVideo_MergeView(struct amigavideo_staticdata *csd, struct View *view,
                          struct amigavideo_vpdata *avpd);
ULONG AmigaVideo_PrepareViewPort(struct amigavideo_staticdata *csd,
    struct amigavideo_vpdata *avpd, struct amigabm_data *bmdata,
    struct ViewPort *vp, const struct View *view, BOOL classic);
void AmigaVideo_DropViewPort(struct amigavideo_staticdata *csd,
    struct amigavideo_vpdata *avpd, struct amigabm_data *bmdata, struct ViewPort *vp);

#endif
