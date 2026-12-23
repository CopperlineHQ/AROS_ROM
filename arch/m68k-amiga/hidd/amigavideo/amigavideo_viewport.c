/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Amiga viewport preparation and Copper-list lifetime.
*/

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/driver.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <intuition/intuitionbase.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#include "amigavideo_bitmap.h"
#include "amigavideo_compositor.h"
#include "blitter.h"
#include "resident_policy.h"

/* Intuition composes and links its own screen fragments. A standalone
 * application View can instead take ownership of its merged program. */
static BOOL applicationCopper(const struct View *view, const struct ViewPort *vp,
                              struct GfxBase *GfxBase)
{
    struct IntuitionBase *ibase;
    BOOL application;

    if (!view || !vp || view->ViewPort != vp || vp->Next ||
        !vp->UCopIns || !vp->UCopIns->FirstCopList)
        return FALSE;
    Forbid();
    ibase = (struct IntuitionBase *)FindName(&SysBase->LibList, "intuition.library");
    application = !ibase || view != &ibase->ViewLord;
    Permit();
    return application;
}

static ULONG BuildViewPort(struct amigavideo_staticdata *csd, struct amigabm_data *bmdata,
    struct ViewPort *vp, const struct View *view, BOOL classic, BOOL native,
    UWORD *longlist, UWORD *shortlist)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;

    bmdata->viewport = vp;

    if (classic || native)
    {
        struct ColorMap *cm = vp->ColorMap;
        BOOL standalone = classic && native && applicationCopper(view, vp, GfxBase);

        bmdata->bytesperrow = vp->RasInfo->BitMap->BytesPerRow;
        if (classic)
        {
            bmdata->diwstartx = (view ? view->DxOffset : 0) +
                                STANDARD_VIEW_X - (standalone ? 0 : STANDARD_XOFFSET);
            bmdata->diwstarty = (view ? view->DyOffset : 0) + STANDARD_VIEW_Y;
        }
        else
        {
            bmdata->diwstartx = csd->startx;
            bmdata->diwstarty = csd->starty;
        }

        /*
         * A classic ViewPort owns its colors in ViewPort->ColorMap.  Seed
         * the temporary driver's private palette before constructing the
         * preliminary display copper list.
         */
        if (cm && bmdata->palette)
        {
            UWORD count = cm->Count;
            UWORD i;

            if (count > csd->max_colors)
                count = csd->max_colors;

            for (i = 0; i < count; i++)
            {
                UWORD hibits = cm->ColorTable[i];
                UWORD lobits = 0;
                UBYTE red = (hibits & 0x0f00) >> 4;
                UBYTE green = hibits & 0x00f0;
                UBYTE blue = (hibits & 0x000f) << 4;

                if (cm->Type > COLORMAP_TYPE_V1_2)
                    lobits = cm->LowColorBits[i];

                red |= (lobits & 0x0f00) >> 8;
                green |= (lobits & 0x00f0) >> 4;
                blue |= lobits & 0x000f;

                bmdata->palette[i * 3 + 0] = red;
                bmdata->palette[i * 3 + 1] = green;
                bmdata->palette[i * 3 + 2] = blue;
            }
        }

        if (!setmode(csd, bmdata, standalone))
            return MVP_NO_DISPLAY;
    }
    else
    {
        /* The bitmap can be older than the current chipset setting. The new
         * list selects its FMODE, so its DMA window has to match. If none
         * fits, the bitmap keeps the one it has. Set the modulo here too:
         * composition skips covered screens, and VBlank can uncover them. */
        setfetchwindow(csd, bmdata, FALSE);
        setbitmap(csd, bmdata);
    }

    if (!bmdata->bmcl)
        return MVP_NO_DSPINS;

    /* setmode() can update an existing Copper list. Keep the newly
     * allocated buffers unpublished until its fragment pointers are ready. */
    bmdata->bmcl->CopLStart = longlist;
    bmdata->bmcl->CopSStart = shortlist;

    D(bug("[AmigaVideo:Hidd] %s: DspIns @ 0x%p for ViewPort @ 0x%p\n",
        __func__, bmdata->bmcl, vp));

    bmdata->bmcl->Count =
        ((IPTR)populatebmcopperlist(csd, bmdata, &bmdata->copld,
                                    bmdata->bmcl->CopLStart, FALSE) -
         (IPTR)bmdata->bmcl->CopLStart) >> 2;

    if (bmdata->interlace)
    {
        populatebmcopperlist(csd, bmdata, &bmdata->copsd,
                             bmdata->bmcl->CopSStart, TRUE);
    }

    setfmode(csd, bmdata);
    setcoppercolors(csd, bmdata, bmdata->palette, TRUE);
    bmdata->track_planes = FALSE;
    bmdata->displayed_pbm = bmdata->pbm;
    bmdata->bitmap_changed = FALSE;
    bmdata->bitmap_set_in_place = FALSE;
    bmdata->palette_changed = FALSE;

    bmdata->bmucl = NULL;
    if (vp->UCopIns && vp->UCopIns->FirstCopList)
    {
#if USE_UCOP_DIRECT
        vp->UCopIns->FirstCopList->CopLStart = bmdata->copld.copper2_tail;
        if (bmdata->interlace)
            vp->UCopIns->FirstCopList->CopSStart =
                bmdata->copsd.copper2_tail;
#endif
        AmigaVideo_ParseCopperlist(csd, bmdata,
                                   vp->UCopIns->FirstCopList);
    }

    return MVP_OK;
}

static void AmigaVideo_FreeDspIns(struct CopList *cl,
                                 struct GfxBase *GfxBase)
{
    if (!cl)
        return;

    FreeVec(cl->CopLStart);
    FreeVec(cl->CopSStart);
    cl->CopLStart = NULL;
    cl->CopSStart = NULL;
    FreeCopList(cl);
}

/*
 * On Kickstart the display runs the merged list built by MrgCop(), so
 * FreeVPortCopLists() on a displayed ViewPort does not change the picture
 * until the next LoadView(), and some old programs free and rebuild the lists
 * of their displayed ViewPort without loading the View again. Here the copper
 * runs the ViewPort's own DspIns, so DeinitViewPort() hands a list that may
 * still be running to this retire list. It is freed once a later composition
 * has replaced it and a frame has passed.
 */
static void AmigaVideo_RetireDspIns(struct amigavideo_staticdata *csd,
                                    struct CopList *cl)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;
    struct amigavideo_retiredcl *r;

    if (!cl)
        return;

    r = AllocMem(sizeof(*r), MEMF_PUBLIC);
    if (!r)
    {
        /* Out of memory: free it now, as before */
        AmigaVideo_FreeDspIns(cl, GfxBase);
        return;
    }
    r->cl = cl;
    Forbid();
    r->compgen = csd->compgen;
    r->next = csd->retiredcl;
    csd->retiredcl = r;
    Permit();
}

static BOOL AmigaVideo_ListIsLoaded(struct CopList *cl, struct GfxBase *GfxBase)
{
    APTR lof = GfxBase->LOFlist, shf = GfxBase->SHFlist;

    return (cl->CopLStart && (cl->CopLStart == lof || cl->CopLStart == shf)) ||
           (cl->CopSStart && (cl->CopSStart == lof || cl->CopSStart == shf));
}

void AmigaVideo_FlushRetiredDspIns(struct amigavideo_staticdata *csd)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;
    struct amigavideo_retiredcl *r, **rp, *done = NULL;

    Forbid();
    if ((UWORD)(csd->framecounter - csd->compframe) >= 2)
    {
        for (rp = &csd->retiredcl; (r = *rp) != NULL; )
        {
            /* a composition without native screens leaves LOF/SHFlist alone */
            if (r->compgen != csd->compgen &&
                !AmigaVideo_ListIsLoaded(r->cl, GfxBase))
            {
                *rp = r->next;
                r->next = done;
                done = r;
            }
            else
                rp = &r->next;
        }
    }
    Permit();

    while ((r = done) != NULL)
    {
        done = r->next;
        AmigaVideo_FreeDspIns(r->cl, GfxBase);
        FreeMem(r, sizeof(*r));
    }
}

/*
 * Take a bitmap out of the compositor's lists, so that neither the
 * compositor nor the VBlank server touches it, or the HIDD_ViewPortData it
 * points to, after the ViewPort has been deinitialised. Returns TRUE if the
 * bitmap was part of the composition, i.e. its lists may still be running.
 */
static BOOL AmigaVideo_DetachComposited(struct amigavideo_staticdata *csd,
                                       struct amigabm_data *bmdata)
{
    struct Node *n;
    BOOL found = FALSE;

    ObtainSemaphore(&csd->composition_lock);
    Disable();
    {
        ForeachNode(&csd->compositedbms, n)
        {
            if (n == &bmdata->node)
            {
                found = TRUE;
                break;
            }
        }
    }
    if (!found)
    {
        ForeachNode(&csd->obscuredbms, n)
        {
            if (n == &bmdata->node)
            {
                found = TRUE;
                break;
            }
        }
    }
    if (found)
    {
        Remove(&bmdata->node);
        bmdata->node.ln_Pri = -1;

        /* its copper fragments, used by the VBlank server to rechain */
        ForeachNode(&csd->c2fragments, n)
        {
            if (n == (struct Node *)&bmdata->copld.cnode)
            {
                Remove(n);
                break;
            }
        }
        ForeachNode(&csd->c2ifragments, n)
        {
            if (n == (struct Node *)&bmdata->copsd.cnode)
            {
                Remove(n);
                break;
            }
        }
    }
    if (csd->updatescroll == bmdata)
        csd->updatescroll = NULL;
    Enable();
    ReleaseSemaphore(&csd->composition_lock);

    return found;
}

ULONG AmigaVideo_PrepareViewPort(struct amigavideo_staticdata *csd,
    struct amigavideo_vpdata *avpd, struct amigabm_data *bmdata,
    struct ViewPort *vp, const struct View *view, BOOL classic)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;
    struct CopList *newcl;
    UWORD *longlist, *shortlist = NULL;
    ULONG retval;

    AmigaVideo_FlushRetiredDspIns(csd);

    struct CopList *oldcl = vp->DspIns;
    struct CopList *bitmaplist = bmdata->bmcl;
    WORD oldheight = bmdata->viewportheight;
    WORD viewportheight = bmdata->height;
    BOOL oldrebuilt = bmdata->rebuilt;
    UWORD capacity;

    /* The visible ViewPort may be shorter than its backing BitMap. */
    if (vp->DHeight > 0 &&
        vp->DHeight < viewportheight)
        viewportheight = vp->DHeight;

    /*
     * A same-layout classic planar ChangeVPBitMap() was already applied
     * directly to the existing copper list by PlanarBM::SetBitMap().
     * Rebuilding and replacing that list would separate a late palette
     * update from its bitmap handoff by one display field.
     */
    if (bmdata->bitmap_set_in_place && oldcl && bmdata->bmcl == oldcl &&
        bmdata->viewportheight == viewportheight)
    {
        bmdata->bitmap_set_in_place = FALSE;
        return MVP_OK;
    }
    capacity = bitmap_copper_capacity(csd, bmdata, vp->UCopIns ? vp->UCopIns->FirstCopList : NULL);
    if (!capacity)
        return MVP_NO_MEM;

    /* The bitmap can be on display already. Keep the VBlank server off its
     * lists until the new ones are complete and composed. */
    bmdata->rebuilt = TRUE;
    newcl = AllocMem(sizeof(struct CopList), MEMF_PUBLIC | MEMF_CLEAR);
    if (!newcl)
    {
        bmdata->rebuilt = oldrebuilt;
        return MVP_NO_MEM;
    }
    longlist = AllocVec(capacity << 2, MEMF_CLEAR | MEMF_CHIP);
    if (longlist && bmdata->interlace)
        shortlist = AllocVec(capacity << 2, MEMF_CLEAR | MEMF_CHIP);
    if (!longlist || (bmdata->interlace && !shortlist))
    {
        FreeVec(longlist);
        AmigaVideo_FreeDspIns(newcl, GfxBase);
        bmdata->rebuilt = oldrebuilt;
        return MVP_NO_MEM;
    }

    bmdata->viewportheight = viewportheight;
    vp->DspIns = newcl;
    bmdata->bmcl = vp->DspIns;
    D(bug("[AmigaVideo:Hidd] %s: allocated DspIns @ 0x%p\n", __func__, bmdata->bmcl));
    bmdata->bmcl->_ViewPort = vp;
    bmdata->bmcl->MaxCount = capacity;
    bmdata->bplcon3 &= ~((1 << 5)|(1 << 1));
    if (vp->ColorMap)
    {
        struct ColorMap *vpcm = vp->ColorMap;
        if (vpcm->Flags & BORDER_BLANKING)
            bmdata->bplcon3 |= (1 << 5);
        if (vpcm->Flags & BORDERSPRITES)
            bmdata->bplcon3 |= (1 << 1);
        switch (vpcm->SpriteResolution)
        {
            case SPRITERESN_35NS:
                if (csd->aga && csd->aga_enabled)
                {
                    bmdata->sprite_res = 2;
                    break;
                }
            case SPRITERESN_70NS:
                bmdata->sprite_res = 1;
                break;

            case SPRITERESN_140NS:
            case SPRITERESN_ECS:
            case SPRITERESN_DEFAULT:
                bmdata->sprite_res = 0;
                break;
        }
    }

    retval = BuildViewPort(csd, bmdata, vp, view, classic, avpd->owns_bitmap, longlist, shortlist);

    if (retval != MVP_OK)
    {
        FreeVec(shortlist);
        FreeVec(longlist);
        AmigaVideo_FreeDspIns(newcl, GfxBase);
        vp->DspIns = oldcl;
        bmdata->bmcl = bitmaplist;
        bmdata->viewportheight = oldheight;
        bmdata->rebuilt = oldrebuilt;
        return retval;
    }

    if (avpd->prepared)
        AmigaVideo_FreeDspIns(oldcl, GfxBase);
    else
    {
        AmigaVideo_FreeDspIns(avpd->retired_dspins, GfxBase);
        avpd->retired_dspins = oldcl;
    }
    avpd->prepared = TRUE;
    return MVP_OK;
}

void AmigaVideo_DropViewPort(struct amigavideo_staticdata *csd,
    struct amigavideo_vpdata *avpd, struct amigabm_data *bmdata, struct ViewPort *vp)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;
    BOOL composited = FALSE;

    AmigaVideo_FlushRetiredDspIns(csd);
    if (bmdata)
    {
        composited = AmigaVideo_DetachComposited(csd, bmdata);
        if (composited && bmdata->bmcl == vp->DspIns)
            bmdata->bmcl = NULL;
        if (bmdata->viewport == vp)
        {
            bmdata->track_planes = FALSE;
            bmdata->viewport = NULL;
        }
    }

    /* It's safe to call these functions on NULL pointers */
    FreeCopList(vp->ClrIns);
    if (composited)
    {
        D(bug("[AmigaVideo:Hidd] %s: ViewPort is displayed, retiring its DspIns\n", __func__));
        AmigaVideo_RetireDspIns(csd, vp->DspIns);
    }
    else
        AmigaVideo_FreeDspIns(vp->DspIns, GfxBase);
    FreeCopList(vp->SprIns);
    if (avpd)
    {
        if (composited)
            AmigaVideo_RetireDspIns(csd, avpd->retired_dspins);
        else
            AmigaVideo_FreeDspIns(avpd->retired_dspins, GfxBase);
        if (avpd->owns_bitmap)
            FreeVec(avpd->bitmap);
        FreeMem(avpd, sizeof(*avpd));
    }

    if (vp->UCopIns)
    {
        struct CopList  *usercopl = vp->UCopIns->FirstCopList;
        while (usercopl)
        {
#if !USE_UCOP_DIRECT
            FreeVec(usercopl->CopLStart);
            FreeVec(usercopl->CopSStart);
#endif
            usercopl->CopLStart;
            usercopl->CopSStart;
            usercopl = usercopl->Next;
        }
        FreeCopList(vp->UCopIns->FirstCopList);
        FreeMem(vp->UCopIns, sizeof(struct UCopList));
    }

    /* Everything has been freed */
    vp->ClrIns  = NULL;
    vp->DspIns  = NULL;
    vp->SprIns  = NULL;
    vp->UCopIns = NULL;
}

void AmigaVideo_ParseCopperlist(struct amigavideo_staticdata *csd, struct amigabm_data *bmdata, struct CopList  *copFirst)
{
    struct CopList  *usercopl = copFirst;

    D(bug("[AmigaVideo:Hidd] %s: FirstCopList = 0x%p\n", __func__, usercopl);)

    if (usercopl->Count > 0)
    {
        struct CopIns *copIns = usercopl->CopIns;
        UWORD *copl, *cops = NULL;
        UWORD *copl_start;
        LONG count = 0, rows;
        BOOL ucend=FALSE, passed = FALSE;

        usercopl->Flags &= ~(1<<15);
        while (usercopl)
        {
            if (usercopl->Count < 0 || count + usercopl->Count > 32767)
                return;
            count += usercopl->Count;
            usercopl = usercopl->Next;
        }
        D(bug("[AmigaVideo:Hidd] %s: %d instructions total\n", __func__, count);)
        usercopl = copFirst;

#if !USE_UCOP_DIRECT
        if (!usercopl->CopLStart)
        {
            /*
             * A WAIT beyond line 255 expands to the wrap marker followed by
             * the actual WAIT.  Reserve the worst case rather than assuming
             * one emitted instruction for every source CopIns.
             */
            usercopl->CopLStart = AllocVec(((count * 2 + 2) << 2), MEMF_CLEAR | MEMF_PUBLIC);
        }
#endif
        copl = usercopl->CopLStart;
        copl_start = copl;
        D(bug("[AmigaVideo:Hidd] %s:   CopList->CopLStart = 0x%p\n", __func__, copl);)
        if (bmdata->interlace != 0)
        {
#if !USE_UCOP_DIRECT
            if (!usercopl->CopSStart)
            {
                usercopl->CopSStart = AllocVec(((count * 2 + 2) << 2), MEMF_CLEAR | MEMF_PUBLIC);
            }
#endif
            cops = usercopl->CopSStart;
            D(bug("[AmigaVideo:Hidd] %s:   CopList->CopList = 0x%p\n", __func__, cops);)
        }

#if USE_UCOP_DIRECT
        /* Applications may edit a source list after MakeVPort. Keep space
         * for a complete link tail even if the new list exceeds capacity. */
        UWORD *copl_end = bmdata->bmcl->CopLStart + (bmdata->bmcl->MaxCount - COPPER_LINK_INSNS) * 2;
#endif
        /* The list counts lines from the top edge of the screen. Include the
         * rows that are scrolled off the top of the display. */
        rows = bmdata->displayheight;
        if (bmdata->topedge < 0)
        {
            rows -= bmdata->topedge;
            if (rows > viewportLines(bmdata))
                rows = viewportLines(bmdata);
        }
        while ((!ucend) && (count-- > 0))
        {
#if USE_UCOP_DIRECT
            if (copl_end - copl < 2)
                break;
#endif
            switch (copIns->OpCode)
            {
                case CPRNXTBUF:
                    D(bug("[AmigaVideo:Hidd] %s:     CPRNXTBUF\n", __func__);)
                    copIns = copIns->u3.nxtlist->CopIns;
                    continue;
                case COPPER_MOVE:
                    D(bug("[AmigaVideo:Hidd] %s:     CMOVE *(%04x) = %04x\n", __func__, copIns->u3.u4.u1.DestAddr, copIns->u3.u4.u2.DestData);)
                    COPPEROUT(copl, copIns->u3.u4.u1.DestAddr, copIns->u3.u4.u2.DestData)
                    if (cops)
                    {
                        COPPEROUT(cops, copIns->u3.u4.u1.DestAddr, copIns->u3.u4.u2.DestData)
                    }
                    break;
                case COPPER_WAIT:
                    {
                        D(bug("[AmigaVideo:Hidd] %s:     CWAIT v0x%02x,h0x%02x\n", __func__, copIns->u3.u4.u1.VWaitPos, copIns->u3.u4.u2.HWaitPos);)
                        /*
                         * The line is relative to the ViewPort, but the
                         * horizontal position is a raw beam position in
                         * colour clocks, as on Kickstart. The first WAIT
                         * word holds the low eight bits of the line, then
                         * bits 7-1 of the horizontal position.
                         */
                        WORD    movey = csd->starty + copIns->u3.u4.u1.VWaitPos + (bmdata->topedge >> bmdata->interlace);
                        UWORD   wait;

                        /* above the raster: do not wait */
                        if (movey < 0)
                            movey = 0;
                        wait = (movey << 8) | (copIns->u3.u4.u2.HWaitPos & 0xFE) | 0x1;

                        /* If its the end of the user copperlist, or the displayheight of the bitmap,  bail out.. */
                        if (!((copIns->u3.u4.u1.VWaitPos == 10000) && (copIns->u3.u4.u2.HWaitPos == 0xFF)) &&
                            (copIns->u3.u4.u1.VWaitPos < (rows >> bmdata->interlace)))
                        {
                            /* Lines from 256 on need a wait for the end of
                               line 255 first: the WAIT has only eight bits
                               of the line. */
                            if (!passed && (movey > 255))
                            {
#if USE_UCOP_DIRECT
                                if (copl_end - copl < 4)
                                {
                                    ucend = TRUE;
                                    break;
                                }
#endif
                                COPPEROUT(copl, 0xFFDF, 0xFFFE)
                            }
                            COPPEROUT(copl, wait, 0xFFFE)
                            if (cops)
                            {
                                if (!passed && (movey > 255))
                                {
                                    COPPEROUT(cops, 0xFFDF, 0xFFFE)
                                }
                                COPPEROUT(cops, wait, 0xFFFE)
                            }
                            if (!passed && (movey > 255))
                            {
                                passed = TRUE;
                            }
                            break;
                        }
                    }
                default:
                    ucend = TRUE;
                    break;
            }
            copIns++;
        }
        if (count > 0)
        {
            /* Fill any deliberately unused source slots when requested. */
            D(bug("[AmigaVideo:Hidd] %s: adjusting for %d unused instructions\n", __func__, count);)
#if defined(USE_COPPER_NOP_FILL)
            while (count-- > 0)
            {
#if USE_UCOP_DIRECT
                if (copl_end - copl < 2)
                    break;
#endif
                COPPEROUT(copl, 0x01fe, 0xfffe)
                if (cops)
                {
                    COPPEROUT(cops, 0x01fe, 0xfffe)
                }
            }
#endif
        }

        /*
         * Record what was actually emitted.  A WAIT whose adjusted vertical
         * position crosses line 255 needs an extra $ffdf/$fffe instruction,
         * while the terminating CEND emits nothing.  Using the source CopIns
         * count here can therefore place the display-list tail on top of the
         * final user instruction (Gunship 2000 loses its INTREQ this way).
         */
        bmdata->bmuclsize = (IPTR)copl - (IPTR)copl_start;
#if USE_UCOP_DIRECT
        bmdata->copld.copper2_tail = copl;
        if (cops)
            bmdata->copsd.copper2_tail = cops;
        else if (bmdata->bmcl->CopSStart)
        {
            /* The short frame list of a non-interlaced screen is a copy. */
            cops = bmdata->bmcl->CopSStart + (copl_start - bmdata->bmcl->CopLStart);
            CopyMem(copl_start, cops, bmdata->bmuclsize);
            bmdata->copsd.copper2_tail = cops + (copl - copl_start);
        }
#endif
        bmdata->bmucl = usercopl;
    }
}

/* A classic program can edit a merged list between MrgCop and LoadView,
 * and free it independently of the ViewPort's intermediate lists. */
static struct cprlist *reserveField(struct cprlist *old, WORD count)
{
    struct cprlist *field;

    if (old && old->start && old->MaxCount >= count)
        return old;
    field = AllocMem(sizeof(*field), MEMF_PUBLIC | MEMF_CLEAR);
    if (field)
    {
        field->start = AllocMem(count * 4, MEMF_CHIP);
        if (!field->start)
        {
            FreeMem(field, sizeof(*field));
            return NULL;
        }
        field->MaxCount = count;
    }
    return field;
}

static void replaceField(struct cprlist *field, struct cprlist *old,
                         struct GfxBase *GfxBase)
{
    if (!old || old == field)
        return;

    /* DMA may still be reading the old field. Keep it on the chain
     * released by FreeCprList rather than freeing it under the beam. */
    if (old->start == GfxBase->LOFlist || old->start == GfxBase->SHFlist)
    {
        while (field->Next)
            field = field->Next;
        field->Next = old;
    }
    else
        FreeCprList(old);
}

static BOOL classicPlanar(const struct BitMap *bitmap)
{
    return !IS_HIDD_BM(bitmap) && bitmap->pad != NATIVE_DISPLAY_BITMAP_PAD;
}

ULONG AmigaVideo_MergeView(struct amigavideo_staticdata *csd, struct View *view,
                          struct amigavideo_vpdata *avpd)
{
    struct GfxBase *GfxBase = (APTR)csd->cs_GfxBase;
    struct ViewPort *vp = view->ViewPort;
    struct amigabm_data *bm = avpd->bitmap;
    struct cprlist *lof, *shf = NULL;
    WORD count;

    if (!bm || !bm->bmcl || bm->viewport != vp ||
        !applicationCopper(view, vp, GfxBase))
        return MCOP_OK;

    /* Applications can attach or replace their user list after MakeVPort.
     * Prepare the fragment with the current source so both fields have room
     * for the user instructions and use the standalone display geometry. */
    if (vp->UCopIns->FirstCopList != bm->bmucl)
    {
        ULONG result = AmigaVideo_PrepareViewPort(csd, avpd, bm, vp, view,
                                                  classicPlanar(bm->pbm));

        if (result != MVP_OK)
            return result == MVP_NO_MEM ? MCOP_NO_MEM : MCOP_NOP;
    }
    if (!bm->bmucl || !bm->bmucl->CopLStart ||
        (bm->interlace && !bm->bmucl->CopSStart))
        return MCOP_NOP;

    /* Resolve the initial WAIT and late user WAITs before the first
     * LoadView. Refresh the palette too, since VBlank updates the live
     * field independently of this intermediate buffer. */
    setdisplayheight(csd, bm, viewportLines(bm));
    setcopperscroll(csd, bm, bm->interlace);
    setcoppercolors(csd, bm, bm->palette, FALSE);
    AmigaVideo_ParseCopperlist(csd, bm, vp->UCopIns->FirstCopList);
    count = (bm->copld.copper2_tail - bm->bmcl->CopLStart) / 2 + 1;
    lof = reserveField(view->LOFCprList, count);
    if (!lof)
        return MCOP_NO_MEM;
    if (bm->interlace)
    {
        shf = reserveField(view->SHFCprList, count);
        if (!shf)
        {
            if (lof != view->LOFCprList)
                FreeCprList(lof);
            return MCOP_NO_MEM;
        }
    }

    /* Publish only after both allocations succeed. Include the end WAIT. */
    setcopperlisttail(csd, bm->copld.copper2_tail, NULL, FALSE);
    CopyMem(bm->bmcl->CopLStart, lof->start, count * 4);
    if (shf)
    {
        setcopperlisttail(csd, bm->copsd.copper2_tail, NULL, FALSE);
        CopyMem(bm->bmcl->CopSStart, shf->start, count * 4);
    }
    replaceField(lof, view->LOFCprList, GfxBase);
    replaceField(shf ? shf : lof, view->SHFCprList, GfxBase);
    view->LOFCprList = lof;
    view->SHFCprList = shf;
    bm->palette_changed = FALSE;
    return MCOP_OK;
}

static ULONG PreparePlanar(APTR context, struct HIDD_ViewPortData *vpd,
                           struct View *view, HIDDT_ModeID modeid)
{
    struct amigavideo_staticdata *csd = context;
    struct ViewPort *vp = vpd->vpe->ViewPort;
    struct BitMap *bitmap = vp->RasInfo->BitMap;
    struct amigavideo_vpdata *avpd = vpd->UserData;
    struct amigabm_data *bmdata, *previous = avpd ? avpd->bitmap : NULL;
    ULONG width = (ULONG)bitmap->BytesPerRow << 3;
    BOOL fresh = avpd == NULL;
    BOOL same_layout;

    if (!bitmap->Depth || bitmap->Depth > 8 || !bitmap->Rows || !width)
        return MVP_NO_DISPLAY;
    for (UBYTE plane = 0; plane < bitmap->Depth; ++plane)
        if (!(TypeOfMem(bitmap->Planes[plane]) & MEMF_CHIP))
            return MVP_NO_DISPLAY;
    if (bitmap->Flags & BMF_INTERLEAVED)
        width /= bitmap->Depth;
    if (width > 32767 || bitmap->Rows > 32767)
        return MVP_NO_DISPLAY;

    if (fresh)
    {
        avpd = AllocMem(sizeof(*avpd), MEMF_PUBLIC | MEMF_CLEAR);
        if (!avpd)
            return MVP_NO_MEM;
    }

    /* Classic screens can enable EHB through ViewPort.Modes while
     * retaining a plain monitor ID in their ColorMap. Use the effective
     * mode for both Copper generation and the layout reuse check. */
    if (classicPlanar(bitmap) && bitmap->Depth == 6 &&
        (vp->Modes & EXTRA_HALFBRITE) && !(modeid & HAM_KEY))
        modeid |= EXTRAHALFBRITE_KEY;

    same_layout = previous && previous->modeid == modeid &&
        previous->width == width && previous->height == bitmap->Rows &&
        previous->depth == bitmap->Depth && previous->bytesperrow == bitmap->BytesPerRow;
    if (same_layout)
        bmdata = previous;
    else
    {
        bmdata = AllocVec(sizeof(*bmdata) + csd->max_colors * 3, MEMF_PUBLIC | MEMF_CLEAR);
        if (!bmdata)
        {
            if (fresh)
                FreeMem(avpd, sizeof(*avpd));
            return MVP_NO_MEM;
        }
        bmdata->palette = (UBYTE *)(bmdata + 1);
        bmdata->node.ln_Pri = -1;
        bmdata->disp = TRUE;
        avpd->owns_bitmap = TRUE;
    }

    WORD viewportheight = vp->DHeight > 0 && vp->DHeight < bitmap->Rows ?
                          vp->DHeight : bitmap->Rows;
    if (same_layout && bmdata->pbm != bitmap && bmdata->bmcl == vp->DspIns &&
        vp->DspIns && bmdata->viewportheight == viewportheight)
    {
        /* Commit palette and plane addresses together when flipping a buffer. */
        bmdata->pbm = bitmap;
        bmdata->bitmap_changed = TRUE;
        commitcopperchanges(csd, bmdata, TRUE);
        return MVP_OK;
    }

    struct BitMap *oldbm = bmdata->pbm;
    bmdata->pbm = bitmap;
    bmdata->modeid = modeid;
    bmdata->width = width;
    bmdata->height = bitmap->Rows;
    bmdata->depth = bitmap->Depth;
    bmdata->bytesperrow = bitmap->BytesPerRow;
    bmdata->res = ((modeid & SUPER_KEY) == SUPER_KEY) ? 2 : ((modeid & HIRES_KEY) != 0);
    bmdata->interlace = (modeid & LORESLACE_KEY) != 0;
    ULONG result = AmigaVideo_PrepareViewPort(csd, avpd, bmdata, vp, view,
                                              classicPlanar(bitmap));
    if (result == MVP_OK)
    {
        if (previous && !same_layout)
        {
            AmigaVideo_DetachComposited(csd, previous);
            FreeVec(previous);
        }
        avpd->bitmap = bmdata;
        vpd->UserData = avpd;
    }
    else
    {
        if (same_layout)
            bmdata->pbm = oldbm;
        else
            FreeVec(bmdata);
        if (fresh)
            FreeMem(avpd, sizeof(*avpd));
    }
    return result;
}

static void ScrollPlanar(APTR context, struct HIDD_ViewPortData *vpd, struct ViewPort *vp)
{
    struct amigavideo_vpdata *avpd = vpd->UserData;
    struct amigabm_data *bmdata = avpd->bitmap;

    AmigaVideo_PositionBitmap(context, bmdata, vp->DxOffset, vp->DyOffset);
    AmigaVideo_ScrollPlanes(context, bmdata);
    vp->DxOffset = bmdata->leftedge;
    vp->DyOffset = bmdata->topedge;
}

static void ColorPlanar(APTR context, struct HIDD_ViewPortData *vpd, HIDDT_Color *colors,
                        ULONG first, ULONG count)
{
    struct amigavideo_vpdata *avpd = vpd->UserData;
    struct pHidd_BitMap_SetColors request = {
        .firstColor = first, .numColors = count, .colors = colors
    };

    setcolors(context, avpd->bitmap, &request);
}

static void ColorPlanar4(APTR context, struct HIDD_ViewPortData *vpd,
                         const UWORD *colors, ULONG count)
{
    struct amigavideo_vpdata *avpd = vpd->UserData;
    setcolors4(context, avpd->bitmap, colors, count);
}

static ULONG ReadPlanarPalette(APTR context, const struct BitMap *bitmap, HIDDT_Color *colors, ULONG capacity)
{
    struct amigavideo_staticdata *csd = context;
    struct amigabm_data *bmdata;
    const struct List *lists[] = { &csd->compositedbms, &csd->obscuredbms };
    ULONG count = 0;

    /* A VBlank can move a viewport between the two lists. Copy its palette
     * while its bitmap and list entry are stable, and do no allocation here. */
    Disable();
    for (unsigned int i = 0; i < 2 && !count; ++i)
    {
        ForeachNode(lists[i], bmdata)
        {
            if (bmdata->pbm == bitmap && bmdata->palette)
            {
                count = 1UL << bmdata->depth;
                if (count > csd->max_colors)
                    count = csd->max_colors;
                if (colors)
                {
                    if (count > capacity)
                        count = capacity;
                    for (ULONG j = 0; j < count; ++j)
                    {
                        colors[j].red   = bmdata->palette[j * 3] * 0x101;
                        colors[j].green = bmdata->palette[j * 3 + 1] * 0x101;
                        colors[j].blue  = bmdata->palette[j * 3 + 2] * 0x101;
                        colors[j].alpha = 0xffff;
                        colors[j].pixval = j;
                    }
                }
                break;
            }
        }
    }
    Enable();
    return count;
}

static BOOL FillPlanar(APTR context, struct BitMap *bitmap, const struct Rectangle *rect, OOP_Object *gc)
{
    HIDDT_DrawMode mode = GC_DRMD(gc);
    return blit_fillrect(context, bitmap, rect->MinX, rect->MinY, rect->MaxX, rect->MaxY,
                         GC_FG(gc), mode, GC_COLMASK(gc));
}

static BOOL TemplatePlanar(APTR context, struct BitMap *bitmap, struct pHidd_BitMap_PutTemplate *tmpl)
{
    if (((IPTR)tmpl->masktemplate & 1) || !(TypeOfMem(tmpl->masktemplate) & MEMF_CHIP))
        return FALSE;
    return blit_puttemplate(context, bitmap, tmpl);
}

static BOOL PatternPlanar(APTR context, struct BitMap *bitmap, struct pHidd_BitMap_PutPattern *pattern)
{
    if (pattern->mask && (((IPTR)pattern->mask & 1) || !(TypeOfMem(pattern->mask) & MEMF_CHIP)))
        return FALSE;
    return blit_putpattern(context, bitmap, pattern);
}

static BOOL CopyPlanar(APTR context, struct BitMap *src, struct BitMap *dst,
                        WORD sx, WORD sy, WORD dx, WORD dy, UWORD width, UWORD height,
                        HIDDT_DrawMode mode, UBYTE mask, PLANEPTR stencil)
{
    if (sx < 0 || sy < 0 || (ULONG)sx + width > (ULONG)src->BytesPerRow * 8 ||
        (ULONG)sy + height > src->Rows)
        return FALSE;
    /* Intuition exposes a copy of the owned screen bitmap header. Treat
     * the two headers as one bitmap when their planes are identical. */
    if (src != dst && src->Planes[0] == dst->Planes[0])
    {
        if (src->BytesPerRow != dst->BytesPerRow || src->Rows != dst->Rows)
            return FALSE;
        for (UBYTE plane = 1; plane < src->Depth; ++plane)
            if (src->Planes[plane] != dst->Planes[plane])
                return FALSE;
        src = dst;
    }
    if (stencil)
        return blit_mask_supported(mode, stencil) &&
            blit_copybox_mask(context, src, dst, sx, sy, width, height, dx, dy, mode, stencil);
    return blit_copybox(context, src, dst, sx, sy, width, height, dx, dy, mode, mask);
}

void AmigaVideo_InitPlanarOps(struct amigavideo_staticdata *csd)
{
    csd->planar = (struct NativePlanarOps){
        .context = csd, .prepare = PreparePlanar,
        .scroll = ScrollPlanar, .colors = ColorPlanar, .colors4 = ColorPlanar4,
        .palette = ReadPlanarPalette,
        .fill = FillPlanar, .template = TemplatePlanar,
        .pattern = PatternPlanar, .copy = CopyPlanar,
        .alignment = csd->aga ? 64 : 16,
        .allocate = OpenResource(DEFERRED_RESIDENT_RESOURCE) != NULL
    };
}
