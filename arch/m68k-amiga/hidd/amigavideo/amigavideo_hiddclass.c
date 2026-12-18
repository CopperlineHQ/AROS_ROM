/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include <exec/libraries.h>
#include <exec/rawfmt.h>
#include <exec/types.h>
#include <exec/resident.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <aros/libcall.h>
#include <proto/alib.h>
#include <proto/graphics.h>
#include <proto/kernel.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <oop/oop.h>

#include <hidd/hidd.h>
#include <aros/symbolsets.h>

#include <string.h>

#include LC_LIBDEFS_FILE

#include "chipset.h"
#include "blitter.h"
#include "amigavideo_compositor.h"

#include "amigavideo_modes.h"

VOID AmigaVideoDisplay__Hidd_Display__NominalDimensions(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_NominalDimensions *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct GfxBase *GfxBase = (struct GfxBase *)csd->cs_GfxBase;

    DB2(bug("[AmigaVideo:Hidd] %s()\n", __func__));

    if (msg->width)
        *(msg->width) = GfxBase->NormalDisplayColumns;
    if (msg->height)
        *(msg->height) = GfxBase->NormalDisplayRows;
    if (msg->depth)
        *(msg->depth) = 2;
}

ULONG AmigaVideoDisplay__Hidd_Display__ModeProperties(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_ModeProperties *msg)
{
    ULONG flags = 0;
    ULONG modeid = msg->modeID;

    flags = DIPF_IS_SPRITES | DIPF_IS_DRAGGABLE |
        DIPF_IS_SPRITES_ATT | DIPF_IS_SPRITES_CHNG_BASE | DIPF_IS_SPRITES_CHNG_PRI |
        DIPF_IS_DBUFFER | DIPF_IS_BEAMSYNC | DIPF_IS_GENLOCK;
    msg->props->NumHWSprites = 8;
    if ((modeid & MONITOR_ID_MASK) == PAL_MONITOR_ID)
        flags |= DIPF_IS_PAL;
    if (modeid & LORESLACE_KEY)
        flags |= DIPF_IS_LACE;
    if (modeid & LORESSDBL_KEY)
        flags |= DIPF_IS_SCANDBL | DIPF_IS_AA;
    if (modeid & HAM_KEY) {
        flags |= DIPF_IS_HAM;
        if (modeid & SUPER_KEY)
            flags |= DIPF_IS_AA;
    }
    if (modeid & EXTRAHALFBRITE_KEY) {
        flags |= DIPF_IS_EXTRAHALFBRITE;
        if (modeid & SUPER_KEY)
            flags |= DIPF_IS_AA;
    }
    if ((modeid & SUPER_KEY) == SUPER_KEY && !(flags & DIPF_IS_AA))
        flags |= DIPF_IS_ECS;
    if (!(modeid & (SPECIAL_MODE_MASK | LORESSDBL_KEY)))
        flags |= DIPF_IS_WB;
    msg->props->DisplayInfoFlags = flags;
    msg->props->CompositionFlags = COMPF_ABOVE;
    DB2(bug("[AmigaVideo:Hidd] %s: %08x = %08x\n", __func__, modeid, flags));
    return sizeof(struct HIDD_ModeProperties);
}

OOP_Object *AmigaVideoCl__Root__New(OOP_Class *cl, OOP_Object *o, struct pRoot_New *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct GfxBase *GfxBase = (struct GfxBase *)csd->cs_GfxBase;
    struct Library *OOPBase = csd->cs_OOPBase;
    struct TagItem mytags[] =
    {
        { aHidd_Name,           (IPTR)"amigavideo.hidd" },
        { aHidd_HardwareName,   0                       },
        { aHidd_ProducerName,   (IPTR)"Commodore"       },
        { TAG_MORE,             (IPTR)msg->attrList     }
    };
    struct pRoot_New mymsg = { .mID = msg->mID, .attrList = mytags };
    struct TagItem mode_tags[] = {
        { aHidd_DMEnum_Priority, (IPTR)-1 },
        { TAG_DONE, 0 }
    };
    struct TagItem display_tags[] = {
        { aHidd_Display_GfxHidd, 0 },
        { aHidd_Display_DMEnumClass, (IPTR)csd->amigadmenumclass },
        { aHidd_Display_ModeTags, (IPTR)mode_tags },
        { aHidd_Display_DriverComposesViewPorts, TRUE },
        { TAG_DONE, 0 }
    };

    if (csd->amigagfxinstance) {
        csd->hiddopencnt++;
        return csd->amigagfxinstance;
    }

    /* These names are immutable and can point directly into the ROM. */
    {
        static const char *const names[][2] =
        {
            { "Amiga OCS Chipset PAL Display Hardware",
              "Amiga OCS Chipset NTSC Display Hardware" },
            { "Amiga ECS Chipset PAL Display Hardware",
              "Amiga ECS Chipset NTSC Display Hardware" },
            { "Amiga AGA Chipset PAL Display Hardware",
              "Amiga AGA Chipset NTSC Display Hardware" }
        };
        UBYTE chipset = csd->aga ? 2 : (csd->ecs_agnus || csd->ecs_denise);

        mytags[1].ti_Data = (IPTR)names[chipset][(GfxBase->DisplayFlags & NTSC) != 0];
    }

    o = (OOP_Object *)OOP_DoSuperMethod(cl, o, &mymsg.mID);
    if (!o)
        return NULL;

    struct amigagfx_data *data = OOP_INST_DATA(cl, o);
    NewList((struct List *)&data->bitmaps);
    csd->amigagfxinstance = o;
    csd->hiddopencnt = 1;
    csd->dpms_level = vHidd_Gfx_DPMSLevel_On;

    display_tags[0].ti_Data = (IPTR)o;
    csd->display = OOP_NewObject(csd->amigadisplayclass, NULL, display_tags);
    if (csd->display)
    {
        OOP_GetAttr(csd->display, aHidd_Display_DMEnumerator, (IPTR *)&csd->dmenum);
        if (csd->dmenum && AmigaVideo_InitModes(csd))
            return o;

        /* graphics.library has not registered this display yet. */
        OOP_DisposeObject(csd->display);
    }
    OOP_CoerceMethod(cl, o, &(OOP_MethodID){ msg->mID - moRoot_New + moRoot_Dispose });
    return NULL;
}

/********** GfxHidd::Dispose()  ******************************/
VOID AmigaVideoCl__Root__Dispose(OOP_Class *cl, OOP_Object *o, OOP_Msg msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);

    EnterFunc(bug("[AmigaVideo:Hidd] %s(o=%p)\n", __func__, o));

    if (--csd->hiddopencnt < 1) {
        D(bug("[AmigaVideo:Hidd] %s: last opener disposed, calling super\n", __func__));
        AmigaVideo_StopDisplayService(csd);
        csd->amigagfxinstance = NULL;
        csd->display = NULL;
        csd->dmenum = NULL;
        OOP_DoSuperMethod(cl, o, msg);
        AmigaVideo_FreeModes(csd);
    }
    ReturnVoid("[AmigaVideo:Hidd] AGFX::Dispose");
}


OOP_Object *AmigaVideoDisplay__Hidd_Display__CreateObject(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_CreateObject *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *OOPBase = csd->cs_OOPBase;
    OOP_Object      *object = NULL;

    EnterFunc(bug("[AmigaVideo:Hidd] %s()\n", __func__));

    if (msg->cl == CSD(cl)->cs_basebm)
    {
        struct Library *UtilityBase = csd->cs_UtilityBase;
        HIDDT_ModeID            modeid;
        struct pHidd_Display_CreateObject   p;
        struct TagItem tags[] =
        {
            { TAG_IGNORE, TAG_IGNORE }, /* Placeholder for aHidd_BitMap_ClassPtr */
            { TAG_MORE, (IPTR)msg->attrList }
        };

        modeid = (HIDDT_ModeID)GetTagData(aHidd_BitMap_ModeID, vHidd_ModeID_Invalid, msg->attrList);
        if (modeid != vHidd_ModeID_Invalid) {
            tags[0].ti_Tag = aHidd_BitMap_ClassPtr;
            tags[0].ti_Data = (IPTR)CSD(cl)->amigabmclass;
            D(bug("[AmigaVideo:Hidd] %s: modeid = %08x\n", __func__, modeid));
        }
        p.mID = msg->mID;
        p.cl = msg->cl;
        p.attrList = tags;

        object = (OOP_Object *)OOP_DoSuperMethod(cl, o, (OOP_Msg)&p);
    }
    else
        object = (OOP_Object *)OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);

    ReturnPtr("[AmigaVideo:Hidd] AGFX::CreateObject", OOP_Object *, object);
}

VOID AmigaVideoCl__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    ULONG idx;
    
    //bug("AmigaVideoCl__Root__Get %x\n", msg->attrID);

    if (IS_GFX_ATTR(msg->attrID, idx))
    {
        //bug("=%x\n", idx);
        switch (idx)
        {
            case aoHidd_Gfx_SupportsDisplayChange:
            case aoHidd_Gfx_SupportsHWCursor:
            case aoHidd_Gfx_NoFrameBuffer:
                *msg->storage = TRUE;
            return;
            case aoHidd_Gfx_IsWindowed:
                *msg->storage = FALSE;
            return;
            case aoHidd_Gfx_DriverName:
                *msg->storage = (IPTR)"AmigaVideo";
            return;
            case aoHidd_Gfx_DisplayDefault:
                *msg->storage = (IPTR)csd->display;
            return;
        }
    }
    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

VOID AmigaVideoDisplay__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    if (msg->attrID == aHidd_Display_SupportsGamma)
    {
        *msg->storage = FALSE;
        return;
    }
    if (msg->attrID == aHidd_Display_SpriteTypes)
    {
        *msg->storage = vHidd_SpriteType_3Plus1;
        return;
    }
    if (msg->attrID == aHidd_Display_DPMSLevel)
    {
        *msg->storage = csd->dpms_level;
        return;
    }

    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

VOID AmigaVideoDisplay__Root__Set(OOP_Class *cl, OOP_Object *o, struct pRoot_Set *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *UtilityBase = csd->cs_UtilityBase;
    struct TagItem *tag, *tstate;

    for (tstate = msg->attrList; (tag = NextTagItem(&tstate)); )
    {
        if (tag->ti_Tag == aHidd_Display_DPMSLevel)
        {
            csd->dpms_level = tag->ti_Data;
        }
    }

    OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

VOID AmigaVideoCl__Root__Set(OOP_Class *cl, OOP_Object *obj, struct pRoot_Set *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *UtilityBase = csd->cs_UtilityBase;
    struct TagItem *tag, *tstate;

    tstate = msg->attrList;
    while((tag = NextTagItem(&tstate)))
    {
        ULONG idx;
        D(bug("[AmigaVideo:Hidd] %s(%x:%p)\n", __func__, tag->ti_Tag, tag->ti_Data));
        if (IS_GFX_ATTR(tag->ti_Tag, idx)) {
            D(bug("[AmigaVideo:Hidd] %s: ->%d\n", __func__, idx));
            switch(idx)
            {
            case aoHidd_Gfx_DisplayChangeCallBack:
                csd->ccb = (void *)tag->ti_Data;
                break;

            case aoHidd_Gfx_DisplayChangeCallBackData:
                csd->ccbdata = (APTR)tag->ti_Data;
                break;

            case aoHidd_Gfx_ActiveCallBack:
                csd->acb = (void *)tag->ti_Data;
                break;

            case aoHidd_Gfx_ActiveCallBackData:
                csd->acbdata = (APTR)tag->ti_Data;
                break;
            }
        }
    }
    OOP_DoSuperMethod(cl, obj, (OOP_Msg)msg);
}

BOOL AmigaVideoCl__Hidd_AmigaGfx__CopyBitMap(OOP_Class *cl, OOP_Object *o,
    struct pHidd_AmigaGfx_CopyBitMap *msg)
{
    return blit_copybox(CSD(cl), msg->src, msg->dest,
        msg->sx, msg->sy, msg->width, msg->height, msg->dx, msg->dy,
        msg->mode, msg->mask);
}

/* The planar BitMap behind a bitmap object: an AmigaVideo bitmap's own, or
   the one a generic planar bitmap wraps. NULL if it is neither. */
static struct BitMap *getplanarbm(struct amigavideo_staticdata *csd, OOP_Object *bm)
{
    struct Library *OOPBase = csd->cs_OOPBase;
    IPTR drawable = 0;
    struct BitMap *pbm = NULL;

    OOP_GetAttr(bm, aHidd_BitMap_AmigaVideo_Drawable, &drawable);
    if (drawable) {
        struct amigabm_data *data = OOP_INST_DATA(OOP_OCLASS(bm), bm);
        pbm = data->pbm;
    } else {
        OOP_GetAttr(bm, aHidd_PlanarBM_BitMap, (IPTR *)&pbm);
    }
    return pbm;
}

VOID AmigaVideoCl__Hidd_Gfx__CopyBox(OOP_Class *cl, OOP_Object *o, struct pHidd_Gfx_CopyBox *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    HIDDT_DrawMode mode = GC_DRMD(msg->gc);
    struct BitMap *srcpbm = NULL;
    struct BitMap *dstpbm;
    BOOL ok = FALSE;
 
    dstpbm = getplanarbm(csd, msg->dest);
    if (dstpbm) {
        /* The source is an AmigaVideo bitmap or a generic planar bitmap
         * (e.g. a plain struct BitMap wrapped by get_planarbm_object). The
         * planes of the latter can be blitted from directly as long as they
         * live in Chip RAM (checked by canblit). This lets callers BltBitMap
         * a hand-built planar BitMap - such as the dosboot animation image -
         * straight to the screen with the hardware blitter instead of
         * falling back to per-pixel C2P. */
        srcpbm = getplanarbm(csd, msg->src);

        if (srcpbm)
            ok = blit_copybox(csd, srcpbm, dstpbm, msg->srcX, msg->srcY, msg->width, msg->height, msg->destX, msg->destY, mode, GC_COLMASK(msg->gc));

    }
    if (!ok)
        OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);
}

BOOL AmigaVideoCl__Hidd_Gfx__CopyBoxMasked(OOP_Class *cl, OOP_Object *o, struct pHidd_Gfx_CopyBoxMasked *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    HIDDT_DrawMode mode = GC_DRMD(msg->gc);
    struct BitMap *srcpbm, *dstpbm;
    BOOL ok = FALSE;
 
    srcpbm = getplanarbm(csd, msg->src);
    dstpbm = getplanarbm(csd, msg->dest);
    /* Plain planar bitmaps can use the same native masked blit as display
       bitmaps. Keep unsupported modes, partial plane masks and non-Chip mask
       buffers on the superclass path. Copy and Or here both request masked
       replacement (0xc0 and 0xe0 in BltMaskBitMapRastPort). */
    if (srcpbm && dstpbm && blit_mask_supported(mode, msg->mask) &&
        srcpbm->Depth == dstpbm->Depth && srcpbm->Depth <= 8 &&
        (GC_COLMASK(msg->gc) & ((1UL << srcpbm->Depth) - 1)) ==
            ((1UL << srcpbm->Depth) - 1)) {
        ok = blit_copybox_mask(csd, srcpbm, dstpbm, msg->srcX, msg->srcY,
                              msg->width, msg->height, msg->destX, msg->destY,
                              mode, msg->mask);
    }
    if (!ok)
        return OOP_DoSuperMethod(cl, o, (OOP_Msg)msg);

    return TRUE;
}

BOOL AmigaVideoDisplay__Hidd_Display__SetCursorShape(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_SetCursorShape *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *OOPBase = csd->cs_OOPBase;
    OOP_Object *gfx = NULL;
    IPTR width, height;
    UWORD maxw, maxh;

    OOP_GetAttr(msg->shape, aHidd_BitMap_Width, &width);
    OOP_GetAttr(msg->shape, aHidd_BitMap_Height, &height);

    maxw = (csd->aga_enabled ? 64 : 16);
    maxh = maxw * 2;

    if (width > maxw || height > maxh)
        return FALSE;

    csd->classic_cursor_data = NULL;
    OOP_GetAttr(o, aHidd_Display_GfxHidd, (IPTR *)&gfx);
    if (!setsprite(csd->amigagfxclass, gfx, width, height, msg))
        return FALSE;

    return TRUE;
}

BOOL AmigaVideoCl__Hidd_AmigaGfx__SetSpriteShape(OOP_Class *cl, OOP_Object *o, struct pHidd_AmigaGfx_SetSpriteShape *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *OOPBase = csd->cs_OOPBase;
    IPTR width, height;
    UWORD maxw, maxh;

    OOP_GetAttr(msg->shape, aHidd_BitMap_Width, &width);
    OOP_GetAttr(msg->shape, aHidd_BitMap_Height, &height);

    maxw = (csd->aga ? 64 : 16);
    maxh = maxw * 2;

    if (width > maxw || height > maxh)
        return FALSE;

    if (msg->spritenum < 1 || msg->spritenum > 7)
        return FALSE;

    return new_setsprite(cl, o, width, height, msg, msg->spritenum);
}

BOOL AmigaVideoCl__Hidd_AmigaGfx__SetClassicCursorData(OOP_Class *cl, OOP_Object *o,
    struct pHidd_AmigaGfx_SetClassicCursorData *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);

    if (!msg->data || msg->height <= 0 || msg->height > 128 ||
        !(TypeOfMem(msg->data) & MEMF_CHIP))
        return FALSE;
    csd->classic_cursor_data = msg->data;
    csd->classic_cursor_height = msg->height;
    csd->classic_cursor_xoffset = msg->xoffset;
    csd->classic_cursor_yoffset = msg->yoffset;
    csd->fmode_spr = 0;
    setspritevisible(csd, csd->cursorvisible);
    return TRUE;
}

BOOL AmigaVideoDisplay__Hidd_Display__GetMaxSpriteSize(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_GetMaxSpriteSize *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    *msg->Width = csd->aga ? 64 : 16;
    *msg->Height = *msg->Width * 2;
    return TRUE;
}

/* position the pointer (spritenum < 0) or a numbered sprite, using the
   resolution and interlace of the screen it is over */
void movesprite(struct amigavideo_staticdata *csd, WORD x, WORD y, int spritenum)
{
    UBYTE res = 0;
    WORD cursy, origin = csd->startx;
    BOOL interlace = FALSE;
    struct amigabm_data *bm;

    ForeachNode(&csd->compositedbms, bm)
    {
        /* A scrolled screen (negative topedge) starts its display band at the top */
        WORD bmtop = bm->topedge < 0 ? 0 : bm->topedge;

        cursy = y;
        if (csd->interlaced)
            cursy >>= 1;
        if (cursy < ((bmtop + bm->displayheight) >> bm->interlace))
        {
            res = bm->res;
            origin = bm->diwstartx;
            interlace = (bm->interlace != 0);
            break;
        }
    }

    if (spritenum < 0)
        setspritepos(csd, x, y, res, interlace, origin);
    else
        new_setspritepos(csd, x, y, res, interlace, spritenum);
}

BOOL AmigaVideoCl__Hidd_AmigaGfx__SetClassicCursorImage(OOP_Class *cl, OOP_Object *o,
    struct pHidd_AmigaGfx_SetClassicCursorImage *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);

    if (!msg->pixels || msg->height <= 0 || msg->height > 32 ||
        !PrepareCursorBuffer(csd, 16, msg->height, 2, msg->xoffset, msg->yoffset))
        return FALSE;

    /* The driver owns the DMA buffer. The pointer object's source can go
     * away as soon as Intuition successfully installs another shape. */
    memcpy(csd->sprite + 2, msg->pixels, msg->height * 2 * sizeof(UWORD));
    csd->classic_cursor_data = NULL;
    csd->fmode_spr = 0;
    movesprite(csd, csd->spritex, csd->spritey, -1);
    setspritevisible(csd, csd->cursorvisible);
    return TRUE;
}

BOOL AmigaVideoDisplay__Hidd_Display__SetCursorPos(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_SetCursorPos *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    movesprite(csd, msg->x, msg->y, -1);
    return TRUE;
}

BOOL AmigaVideoCl__Hidd_AmigaGfx__SetSpritePos(OOP_Class *cl, OOP_Object *o, struct pHidd_AmigaGfx_SetSpritePos *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    if (msg->spritenum < 1 || msg->spritenum > 7)
        return FALSE;
    movesprite(csd, msg->x, msg->y, msg->spritenum);
    return TRUE;
}

VOID AmigaVideoDisplay__Hidd_Display__SetCursorVisible(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_SetCursorVisible *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    setspritevisible(csd, msg->visible);
}

VOID AmigaVideoCl__Hidd_AmigaGfx__SetSpriteVisible(OOP_Class *cl, OOP_Object *o, struct pHidd_AmigaGfx_SetSpriteVisible *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    if (msg->spritenum >= 1 && msg->spritenum <= 7)
        new_setspritevisible(csd, msg->visible, msg->spritenum);
}

ULONG AmigaVideoDisplay__Hidd_Display__MakeViewPort(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_MakeViewPort *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct HIDD_ViewPortData *vpd = msg->Data;
    struct amigavideo_vpdata *avpd = vpd->UserData;
    struct ViewPort *vp = vpd->vpe->ViewPort;

    if (!vpd->Bitmap || OOP_OCLASS(vpd->Bitmap) != csd->amigabmclass)
        return MVP_NO_DISPLAY;

    if (!avpd)
    {
        avpd = AllocMem(sizeof(*avpd), MEMF_PUBLIC | MEMF_CLEAR);
        if (!avpd)
            return MVP_NO_MEM;
        vpd->UserData = avpd;
    }

    return AmigaVideo_PrepareViewPort(csd, avpd,
        OOP_INST_DATA(csd->amigabmclass, vpd->Bitmap), vp, msg->view,
        !IS_HIDD_BM(vp->RasInfo->BitMap));
}

void AmigaVideoDisplay__Hidd_Display__DeinitViewPort(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_DeinitViewPort *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct HIDD_ViewPortData *vpd = msg->Data;
    struct amigavideo_vpdata *avpd = vpd->UserData;
    struct amigabm_data *bmdata = NULL;

    if (avpd && avpd->owns_bitmap)
        bmdata = avpd->bitmap;
    else if (vpd->Bitmap && OOP_OCLASS(vpd->Bitmap) == csd->amigabmclass)
        bmdata = OOP_INST_DATA(csd->amigabmclass, vpd->Bitmap);

    AmigaVideo_DropViewPort(csd, avpd, bmdata, vpd->vpe->ViewPort);
    vpd->UserData = NULL;
}

ULONG AmigaVideoDisplay__Hidd_Display__InitViewPorts(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_InitViewPorts *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);

    for (struct HIDD_ViewPortData *vpd = msg->Data; vpd; vpd = vpd->Next)
    {
        if (vpd->Bitmap && OOP_OCLASS(vpd->Bitmap) == csd->amigabmclass)
        {
            struct amigabm_data *bmdata = OOP_INST_DATA(csd->amigabmclass, vpd->Bitmap);
            bmdata->viewport = vpd->vpe->ViewPort;
        }
    }
    struct amigavideo_vpdata *avpd = msg->Data ? msg->Data->UserData : NULL;
    if (avpd && avpd->owns_bitmap && !msg->Data->Next)
        return AmigaVideo_MergeView(csd, msg->view, avpd);
    return MCOP_OK;
}

ULONG AmigaVideoDisplay__Hidd_Display__ShowViewPorts(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_ShowViewPorts *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct amigavideo_vpdata *viewports = NULL;
    struct amigavideo_vpdata **tail = &viewports;
    struct ViewPort *first = msg->Data ? msg->Data->vpe->ViewPort : NULL;

    AmigaVideo_FlushRetiredDspIns(csd);

    /* Resolve bitmap objects at the HIDD boundary. The compositor consumes
     * native viewport and bitmap state directly. */
    for (struct HIDD_ViewPortData *vpd = msg->Data; vpd; vpd = vpd->Next)
    {
        struct amigavideo_vpdata *avpd = vpd->UserData;

        if (!avpd)
            continue;
        if (!avpd->owns_bitmap)
        {
            if (!vpd->Bitmap || OOP_OCLASS(vpd->Bitmap) != csd->amigabmclass)
                continue;
            avpd->bitmap = OOP_INST_DATA(csd->amigabmclass, vpd->Bitmap);
        }
        avpd->viewport = vpd->vpe->ViewPort;
        *tail = avpd;
        tail = &avpd->display_next;
    }
    *tail = NULL;
    AmigaVideo_Compose(csd, viewports, first);

    /* Retired lists are no longer chained in; free them a frame from now. */
    Forbid();
    csd->compgen++;
    csd->compframe = csd->framecounter;
    Permit();

    for (struct amigavideo_vpdata *vp = viewports; vp; vp = vp->display_next)
        vp->prepared = FALSE;

    return TRUE;
}

VOID AmigaVideoDisplay__Hidd_Display__DisplayToBMCoords(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_DisplayToBMCoords *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct amigabm_data *tbmdata;

    D(bug("[AmigaVideo:Hidd] %s: Target BitMap Object @ 0x%p\n", __func__, msg->Target));

    tbmdata = OOP_INST_DATA(OOP_OCLASS(msg->Target), msg->Target);
    if ((csd->interlaced && (tbmdata->interlace != 0)) ||
        (!csd->interlaced && (tbmdata->interlace == 0)))
    {
        *msg->TargetY = msg->DispY;
    }
    else if (csd->interlaced && (tbmdata->interlace == 0))
    {
        *msg->TargetY = msg->DispY >> 1;
    }
    else
        *msg->TargetY = msg->DispY << 1;

    switch (tbmdata->res)
    {
        case 2:
            *msg->TargetX = msg->DispX;
            break;
        
        case 1:
            if (csd->displaywidth > (REZ_X_MIN << 1))
                *msg->TargetX = msg->DispX >> 1;
            else
                *msg->TargetX = msg->DispX;
            break;

        default:
            if (csd->displaywidth > (REZ_X_MIN << 1))
                *msg->TargetX = msg->DispX >> 2;
            if (csd->displaywidth > REZ_X_MIN)
                *msg->TargetX = msg->DispX >> 1;
            else
                *msg->TargetX = msg->DispX;
            break;
    }
    D(bug("[AmigaVideo:Hidd] %s: %d,%d -> %d,%d\n", __func__, msg->DispX, msg->DispY, *msg->TargetX, *msg->TargetY));
}

VOID AmigaVideoDisplay__Hidd_Display__BMToDisplayCoords(OOP_Class *cl, OOP_Object *o, struct pHidd_Display_BMToDisplayCoords *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct amigabm_data *tbmdata;

    D(bug("[AmigaVideo:Hidd] %s: Target BitMap Object @ 0x%p\n", __func__, msg->Target));

    tbmdata = OOP_INST_DATA(OOP_OCLASS(msg->Target), msg->Target);
    if ((csd->interlaced && (tbmdata->interlace != 0)) ||
        (!csd->interlaced && (tbmdata->interlace == 0)))
    {
        *msg->DispY = msg->TargetY;
    }
    else if (csd->interlaced && (tbmdata->interlace == 0))
    {
        *msg->DispY = msg->TargetY << 1;
    }
    else
        *msg->DispY = msg->TargetY >> 1;

    switch (tbmdata->res)
    {
        case 2:
            *msg->DispX = msg->TargetX;
            break;
        
        case 1:
            if (csd->displaywidth > (REZ_X_MIN << 1))
                *msg->DispX = msg->TargetX << 1;
            break;

        default:
            if (csd->displaywidth > (REZ_X_MIN << 1))
                *msg->DispX = msg->TargetX << 2;
            if (csd->displaywidth > REZ_X_MIN)
                *msg->DispX = msg->TargetX << 1;
            else
                *msg->DispX = msg->TargetX;
            break;
    }
    D(bug("[AmigaVideo:Hidd] %s: %d,%d -> %d,%d\n", __func__, msg->TargetX, msg->TargetY, *msg->DispX, *msg->DispY));
}

/* the attribute bases and where each one is kept in the static data */
#define ABOFF(f) offsetof(struct amigavideo_staticdata, f)
static const char * const attrbaseids[] = {
    IID_Hidd, IID_Hidd_BitMap, IID_Hidd_PlanarBM, IID_Hidd_BitMap_AmigaVideo,
    IID_Hidd_GC, IID_Hidd_Sync, IID_Hidd_Gfx, IID_Hidd_Display, IID_Hidd_DMEnum,
    IID_Hidd_PixFmt, IID_Hidd_ColorMap
};
static const UBYTE attrbaseoffs[] = {
    ABOFF(hiddAttrBase), ABOFF(hiddBitMapAttrBase), ABOFF(hiddPlanarBitMapAttrBase),
    ABOFF(hiddAmigaVideoBitMapAttrBase), ABOFF(hiddGCAttrBase), ABOFF(hiddSyncAttrBase),
    ABOFF(hiddGfxAttrBase), ABOFF(hiddDisplayAttrBase), ABOFF(hiddDMEnumAttrBase),
    ABOFF(hiddPixFmtAttrBase), ABOFF(hiddColorMapAttrBase)
};
#define NUMATTRBASES (sizeof(attrbaseoffs))
_Static_assert(sizeof(attrbaseids) / sizeof(attrbaseids[0]) == NUMATTRBASES,
               "one offset for each interface id");
_Static_assert(ABOFF(hiddColorMapAttrBase) < 256, "attribute base offsets must fit a byte");

static void freeattrbases(struct amigavideo_staticdata *csd)
{
    struct Library *OOPBase = csd->cs_OOPBase;
    UBYTE i;

    for (i = 0; i < NUMATTRBASES; i++)
        OOP_ReleaseAttrBase(attrbaseids[i]);
}

int Init_AmigaVideoClass(LIBBASETYPEPTR LIBBASE)
{
    struct amigavideo_staticdata *csd = &LIBBASE->csd;
    struct Library *OOPBase = csd->cs_OOPBase;
    BOOL ok = TRUE;
    UBYTE i;

    D(bug("[AmigaVideo:Hidd] %s()\n", __func__));
    for (i = 0; i < NUMATTRBASES; i++)
    {
        OOP_AttrBase ab = OOP_ObtainAttrBase(attrbaseids[i]);

        *(OOP_AttrBase *)((UBYTE *)csd + attrbaseoffs[i]) = ab;
        if (!ab)
            ok = FALSE;
    }

    if (!ok)
    {
        D(bug("[AmigaVideo:Hidd] %s: failed to obtain attribute bases\n", __func__));
        freeattrbases(csd);
        return 0;
    }

    return TRUE;
}

static int Expunge_AmigaVideoClass(LIBBASETYPEPTR LIBBASE)
{
    struct amigavideo_staticdata *csd = &LIBBASE->csd;
    D(bug("[AmigaVideo:Hidd] %s()\n", __func__));
    freeattrbases(csd);
    return TRUE;
}

ADD2EXPUNGELIB(Expunge_AmigaVideoClass, 1)
