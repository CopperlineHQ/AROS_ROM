/*
    Copyright (C) 2019-2026, The AROS Development Team. All rights reserved.
*/

/* Native Copper-list composition. */
#include <graphics/monitor.h>
#include <graphics/modeid.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/intuition.h>

#include "amigavideo_hidd.h"
#include "amigavideo_compositor.h"
#include "amigavideo_bitmap.h"
#include "../../graphics/viewport_order.h"

static void DisplayServiceTask(struct IntuitionBase *IntuitionBase)
{
    while (!(Wait(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F) & SIGBREAKF_CTRL_C))
        RethinkDisplay();

    CloseLibrary((struct Library *)IntuitionBase);
}

static void StartDisplayService(struct amigavideo_staticdata *csd)
{
    struct IntuitionBase *IntuitionBase =
        (struct IntuitionBase *)OpenLibrary("intuition.library", 0);

    if (IntuitionBase)
    {
        csd->svcTask = NewCreateTask(
            TASKTAG_NAME, "AmigaVideo display housekeeper",
            TASKTAG_PRI, 127,
            TASKTAG_STACKSIZE, 2048,
            TASKTAG_PC, DisplayServiceTask,
            TASKTAG_ARG1, IntuitionBase,
            TAG_DONE);

        if (!csd->svcTask)
            CloseLibrary((struct Library *)IntuitionBase);
    }
}

void AmigaVideo_InitComposition(struct amigavideo_staticdata *csd)
{
    InitSemaphore(&csd->composition_lock);
    NEWLIST(&csd->compositedbms);
    NEWLIST(&csd->obscuredbms);
    NEWLIST(&csd->c2fragments);
    NEWLIST(&csd->c2ifragments);
}

void AmigaVideo_StopDisplayService(struct amigavideo_staticdata *csd)
{
    struct Task *task = csd->svcTask;

    /* Stop the VBlank server from signalling this task again. */
    csd->svcTask = NULL;
    if (task)
        Signal(task, SIGBREAKF_CTRL_C);
}

/* take every bitmap off a stack, dropping the short frame copper list of
   the non-interlaced ones */
static void emptybmstack(struct List *stack)
{
    struct amigabm_data *bmdata, *bmdatnext;

    ForeachNodeSafe(stack, bmdata, bmdatnext)
    {
        bmdata->node.ln_Pri = -1;
        Remove(&bmdata->node);
        if ((bmdata->interlace == 0) && (bmdata->bmcl))
        {
            FreeVec(bmdata->bmcl->CopSStart);
            bmdata->bmcl->CopSStart = NULL;
        }
    }
}

void AmigaVideo_Compose(struct amigavideo_staticdata *csd, struct amigavideo_vpdata *viewports,
                        struct ViewPort *first)
{
    struct GfxBase *GfxBase = (struct GfxBase *)csd->cs_GfxBase;
    struct amigabm_data *bmdata, *bmdatprev;
    UWORD visdwidth, visdheight;

    D(bug("[AmigaVideo:Compositor] %s()\n", __func__));

    ObtainSemaphore(&csd->composition_lock);

    /*
     * detach existing list contents...
     */
    emptybmstack(&csd->compositedbms);
    emptybmstack(&csd->obscuredbms);
    {
        struct Node *frag, *fragtmp;
        ForeachNodeSafe(&csd->c2fragments, frag, fragtmp)
        {
            Remove(frag);
        }

        ForeachNodeSafe(&csd->c2ifragments, frag, fragtmp)
        {
            Remove(frag);
        }
    }

    /* reset base display characteristics */
    csd->palmode = (GfxBase->DisplayFlags & NTSC) == 0;
    csd->interlaced = FALSE;
    visdwidth = 320; // TODO: check the lowest supported mode..
    visdheight = 200;

    if (viewports)
    {
        LONG screen_start, screen_finish = (STANDARD_DENISE_MAX << 1);
        struct copper2data *clfirst;
        int scdepth = 0;

        for (struct amigavideo_vpdata *vp = viewports; vp; vp = vp->display_next)
        {
            UWORD modeheight = 200;

            bmdata = vp->bitmap;
            /* One native bitmap has one pair of Copper fragments. */
            if (bmdata->node.ln_Pri >= 0)
                continue;
            bmdata->viewport = vp->viewport;
            bmdata->node.ln_Pri = scdepth++;

            /* Only an interlaced viewport can require a rethink when
             * VBlank brings an obscured screen back into view. */
            if (bmdata->interlace && !csd->svcTask)
                StartDisplayService(csd);

            D(
              bug("[AmigaVideo:Compositor] %s: ** valid amigavideo bitmap @ depth %d\n", __func__, bmdata->node.ln_Pri);
              bug("[AmigaVideo:Compositor] %s:    bmdata @ 0x%p\n", __func__, bmdata);
              bug("[AmigaVideo:Compositor] %s:    x = %d\n", __func__, (LONG)bmdata->leftedge);
              bug("[AmigaVideo:Compositor] %s:    y = %d\n", __func__, (LONG)bmdata->topedge);
             )

            if ((LONG)bmdata->topedge < (LONG)screen_finish)
                screen_finish = bmdata->topedge - (bmdata->copld.extralines + 1);
            else
            {
                D(bug("[AmigaVideo:Compositor] %s: # screen is obscured - skipping...\n", __func__);)
                AddTail(&csd->obscuredbms, &bmdata->node);
                continue;
            }

            if ((bmdata->modeid & MONITOR_ID_MASK) == PAL_MONITOR_ID) {
                modeheight += 56;
                csd->palmode = TRUE;
            }

            if (bmdata->interlace != 0)
            {
                modeheight <<= bmdata->interlace;
                csd->interlaced = TRUE;
            }

            if (visdheight < modeheight)
                visdheight = modeheight;

            switch (bmdata->res)
            {
            case 2:
                    if (visdwidth < 1280)
                            visdwidth = 1280;
                    break;
            case 1:
                    if (visdwidth < 640)
                            visdwidth = 640;
                    break;
            }
            /*
             * enqueue the bitmap based on its Y co-ord, so
             * that the list can be iterated over chaining the copperlist's ..
             */
            ForeachNode(&csd->compositedbms, bmdatprev)
            {
                if (bmdata->topedge < bmdatprev->topedge)
                    break;
            }
            if (bmdatprev)
            {
                bmdata->node.ln_Pred                = bmdatprev->node.ln_Pred;
                bmdata->node.ln_Succ                = &bmdatprev->node;
                bmdatprev->node.ln_Pred->ln_Succ    = &bmdata->node;
                bmdatprev->node.ln_Pred             = &bmdata->node;
            }
            else
                AddTail(&csd->compositedbms, &bmdata->node);
        }

        setpalntsc(csd);
        screen_finish = 0;

        D(
            bug("[AmigaVideo:Compositor] %s: display = %dx%d", __func__, visdwidth, visdheight);
            if (csd->interlaced)
                bug(", contains an interlaced screen");
            bug("\n");
         )

        ForeachNode(&csd->compositedbms, bmdata)
        {
            struct ViewPort *bmvp = bmdata->viewport;

            D(bug("[AmigaVideo:Compositor] %s:  -- adjusting copperlist data for viewport @ 0x%p\n", __func__, bmvp);)

            AddTail(&csd->c2fragments, &bmdata->copld.cnode);
            D(bug("[AmigaVideo:Compositor] %s:  -- ViewPort->DspIns    = 0x%p\n", __func__, bmvp->DspIns);)
            D(bug("[AmigaVideo:Compositor] %s:  --         ->CopLStart = 0x%p\n", __func__, bmvp->DspIns->CopLStart);)
            if (bmdata->interlace != 0)
            {
                D(bug("[AmigaVideo:Compositor] %s:  --         ->CopSStart = 0x%p\n", __func__, bmvp->DspIns->CopSStart);)
                AddTail(&csd->c2ifragments, &bmdata->copsd.cnode);
            }
            else if (csd->interlaced)
            {
                initvpicopper(bmvp,bmdata);

                AddTail(&csd->c2ifragments, &bmdata->copsd.cnode);
            }

            /* calculate and adjust the screens visible region */
            screen_start = bmdata->topedge;
            if (bmdata->node.ln_Succ && bmdata->node.ln_Succ->ln_Succ)
            {
                screen_finish = ((struct amigabm_data *)(bmdata->node.ln_Succ))->topedge - (((struct amigabm_data *)(bmdata->node.ln_Succ))->copld.extralines + 1);
                if ((bmdata->interlace != 0) && (((struct amigabm_data *)(bmdata->node.ln_Succ))->interlace == 0))
                    screen_finish <<= 1;
                else if ((bmdata->interlace == 0) && (((struct amigabm_data *)(bmdata->node.ln_Succ))->interlace != 0))
                    screen_finish >>= 1;
            }
            else
            {
                /* The bitmap height is relative to its display top edge. */
                screen_finish = bmdata->topedge + viewport_lines(bmdata) - 1;
            }
            setdisplayheight(csd, bmdata, (screen_finish - screen_start) + 1);
            D(bug("[AmigaVideo:Compositor] %s:  -- screen range = %d -> %d (%d rows)\n", __func__, screen_start, screen_finish, bmdata->displayheight);)
            setcopperscroll(csd, bmdata, ((csd->interlaced == TRUE) || (bmdata->interlace != 0)));

#if USE_UCOP_DIRECT
            /*
             * MakeViewPort() runs before the compositor has calculated the
             * visible height of a newly attached bitmap. Reparse its user
             * copper list now that displayheight is valid; otherwise a WAIT
             * on the first visible line is mistaken for the end of the list.
             */
            if (bmdata->bmucl)
                AmigaVideo_ParseCopperlist(csd, bmdata,
                                           bmvp->UCopIns->FirstCopList);
#else
            if ((bmdata->bmucl) && !(bmdata->bmucl->Flags & (1<<15)))
            {
                D(bug("[AmigaVideo:Compositor] %s:  -- copying user-copperlist data ...\n", __func__);)
                CopyMemQuick(bmdata->bmucl->CopLStart, bmdata->copld.copper2_tail, bmdata->bmuclsize);
                bmdata->copld.copper2_tail = (APTR)((IPTR)bmdata->copld.copper2_tail + bmdata->bmuclsize);
                if ((bmdata->interlace != 0) || (csd->interlaced))
                {
                    if (bmdata->bmucl->CopSStart)
                        CopyMemQuick(bmdata->bmucl->CopSStart, bmdata->copsd.copper2_tail, bmdata->bmuclsize);
                    else
                        CopyMemQuick(bmdata->bmucl->CopLStart, bmdata->copsd.copper2_tail, bmdata->bmuclsize);
                    bmdata->copsd.copper2_tail = (APTR)((IPTR)bmdata->copsd.copper2_tail + bmdata->bmuclsize);
                }
                bmdata->bmucl->Flags |= (1<<15);
            }
#endif

            /* link the copperlist fragments */
            if (bmdata->copld.cnode.mln_Pred && bmdata->copld.cnode.mln_Pred->mln_Pred)
            {
                setcopperlisttail(csd, ((struct copper2data *)bmdata->copld.cnode.mln_Pred)->copper2_tail, bmdata->bmcl->CopLStart, TRUE);                        // PREV CopL >> THIS CopL
                D(bug("[AmigaVideo:Compositor] %s:     CopL @ 0x%p jmp to CopL @ 0x%p\n", __func__, bmdata->copld.cnode.mln_Pred, &bmdata->copld);)
            }
            else
            {
                /* update the copper1 data to reflect the topmost screen */
                updatecopper1top(csd, bmdata);
            }

            if ((bmdata->interlace != 0) || (csd->interlaced))
            {
                if (bmdata->copsd.cnode.mln_Pred && bmdata->copsd.cnode.mln_Pred->mln_Pred)
                {
                    setcopperlisttail(csd, ((struct copper2data *)bmdata->copsd.cnode.mln_Pred)->copper2_tail, bmdata->bmcl->CopSStart, TRUE);                   // PREV CopS >> THIS CopS
                    D(bug("[AmigaVideo:Compositor] %s:     CopS @ 0x%p jmp to CopS @ 0x%p\n", __func__, bmdata->copsd.cnode.mln_Pred, &bmdata->copsd);)
                    clfirst = (struct copper2data *)GetHead(&csd->c2ifragments);
                    bmdatprev = BMDATFROMCOPSD(clfirst);
                    setcopperlisttail(csd, bmdata->copld.copper2_tail, bmdatprev->bmcl->CopSStart, FALSE);                                                        // THIS CopL -> FIRST CopS
                    D(bug("[AmigaVideo:Compositor] %s:     CopL @ 0x%p point to CopS @ 0x%p\n", __func__, &bmdata->copld, clfirst);)
                }
                else
                {
                    setcopperlisttail(csd, bmdata->copld.copper2_tail, bmdata->bmcl->CopSStart, FALSE);                                                           // THIS CopL -> THIS CopS
                    D(bug("[AmigaVideo:Compositor] %s:     CopL @ 0x%p point to CopS @ 0x%p\n", __func__, &bmdata->copld, &bmdata->copsd);)
                }

                bmdatprev = BMDATFROMCOPLD(GetHead(&csd->c2fragments));
                setcopperlisttail(csd, bmdata->copsd.copper2_tail, bmdatprev->bmcl->CopLStart, FALSE);                                                           // THIS CopS -> FIRST CopL
                D(bug("[AmigaVideo:Compositor] %s:     CopS @ 0x%p point to CopL @ 0x%p\n", __func__, &bmdata->copsd, &bmdatprev->copld);)
            }
            else
            {
                if (!IsListEmpty(&csd->c2ifragments))
                {
                    clfirst = (struct copper2data *)GetHead(&csd->c2ifragments);
                    bmdatprev = BMDATFROMCOPSD(clfirst);
                    D(bug("[AmigaVideo:Compositor] %s:     CopL @ 0x%p point to CopS @ 0x%p\n", __func__, &bmdata->copld, clfirst);)
                    setcopperlisttail(csd, bmdata->copld.copper2_tail, bmdatprev->bmcl->CopSStart, FALSE);                                                      // THIS CopL -> FIRST CopS
                }
                else
                {
                    clfirst = (struct copper2data *)GetHead(&csd->c2fragments);
                    bmdatprev = BMDATFROMCOPLD(clfirst);
                    D(bug("[AmigaVideo:Compositor] %s:     CopL @ 0x%p point to CopL @ 0x%p\n", __func__, &bmdata->copld, clfirst);)
                    setcopperlisttail(csd, bmdata->copld.copper2_tail, bmdatprev->bmcl->CopLStart, FALSE);                                                      // THIS CopL -> FIRST CopL
                }
            }

            bmdata->vis = TRUE;
            setbitmap(csd, bmdata);
        }
    }

    if (!IsListEmpty(&csd->c2fragments))
    {
        volatile struct Custom *custom = (struct Custom*)0xdff000;
        struct copper2data *clfirst = (struct copper2data *)GetHead(&csd->c2fragments);
        bmdatprev = BMDATFROMCOPLD(clfirst);

        struct View *view = GfxBase->ActiView;

        /* An application may have edited the merged fields since MrgCop.
         * Select those directly, without overwriting the caller's moves. */
        if (view && first && view->ViewPort == first && !first->Next &&
            first->UCopIns && view->LOFCprList && view->LOFCprList->start)
        {
            GfxBase->LOFlist = view->LOFCprList->start;
            GfxBase->SHFlist = view->SHFCprList ? view->SHFCprList->start : GfxBase->LOFlist;
        }
        else
        {
            GfxBase->LOFlist = bmdatprev->bmcl->CopLStart;
            if (IsListEmpty(&csd->c2ifragments))
                GfxBase->SHFlist = GfxBase->LOFlist;
            else
            {
                bmdatprev = BMDATFROMCOPSD(GetHead(&csd->c2ifragments));
                GfxBase->SHFlist = bmdatprev->bmcl->CopSStart;
            }
        }

        GfxBase->Modes = clfirst->copper2_scroll[3];
        D(bug("[AmigaVideo:Compositor] %s: Gfxbase->Modes = %04x\n", __func__, GfxBase->Modes);)

        custom->dmacon = 0x8100;

        if ((csd->displaywidth != visdwidth) || (csd->displayheight != visdheight))
                {
                        csd->displaywidth = visdwidth;
                        csd->displayheight = visdheight;
                        if (csd->ccb)
                        {
                                struct HIDD_DisplayCharacteristicData dchardata;
                                dchardata.dBounds.MaxX = csd->displaywidth - 1;
                                dchardata.dBounds.MinX = 0;
                                dchardata.dBounds.MaxY = csd->displayheight - 1;
                                dchardata.dBounds.MinY = 0;
                D(bug("[AmigaVideo:Compositor] %s: Notifying DisplayChange %dx%d\n", __func__,  csd->displaywidth, csd->displayheight);)
                                csd->ccb(csd->acbdata, vHidd_Gfx_DisplayChange_Characteristics, &dchardata);
                        }
                }

        if (csd->acb)
        {
            /* Report the display as active only when the screen it shows on
               top is the frontmost screen overall. A native display that
               shares its output with an RTG one (UAE, scan-doubled setups)
               is (re)composed whenever any screen changes, and claiming the
               pointer then would take it away from the RTG screen the user
               just brought to the front */
            if (first && GfxBase->ActiView && GetDisplayOrder(GfxBase->ActiView, GfxBase).first == first)
                csd->acb(csd->acbdata, NULL);
        }
    }
    else {
        D(bug("[AmigaVideo:Compositor] %s:  no visible screens .. blanking\n", __func__);)
        resetmode(csd);

        if (csd->ccb)
        {
            struct HIDD_DisplayStateData dstate;
            csd->ccb(csd->acbdata, vHidd_Gfx_DisplayChange_State, &dstate);
        }
    }

    ReleaseSemaphore(&csd->composition_lock);
}

void AmigaVideo_MoveBitmap(struct amigavideo_staticdata *csd, struct amigabm_data *bitmap)
{
    ObtainSemaphore(&csd->composition_lock);
    setscroll(csd, bitmap);
    ReleaseSemaphore(&csd->composition_lock);
}

void AmigaVideo_PositionBitmap(struct amigavideo_staticdata *csd, struct amigabm_data *data,
                                LONG newxoffset, LONG newyoffset)
{
    /* Negative offsets scroll into the bitmap. Positive offsets position
     * it on the monitor, where a short panel can start below its own
     * height. Keep at least one line in view in either direction. */
    BOOL pal = csd->palmode || (data->modeid & MONITOR_ID_MASK) == PAL_MONITOR_ID;
    LONG rows = (REZ_Y_MIN + (pal ? REZ_PAL_LINES : 0)) << data->interlace;
    if (newyoffset <= -data->height)
        newyoffset = -(data->height - 1);
    if (newyoffset >= rows)
        newyoffset = rows - 1;

    /*
     * An OCS display fragment cannot cross the 8-bit vertical-counter
     * rollover without changing a live Copper list.  Keep its first line on
     * the safe side of the rollover; ECS Denise uses DIWHIGH and is exempt.
     */
    if (data->disp && !csd->ecs_denise)
    {
        LONG maxyoffset = ((REZ_Y_MIN + REZ_PAL_LINES - 1 - csd->starty)
                           << data->interlace);

        if (newyoffset > maxyoffset)
            newyoffset = maxyoffset;
    }

    if ((newxoffset != data->leftedge) || (newyoffset != data->topedge))
    {
        data->leftedge = newxoffset;
        data->topedge = newyoffset;
        if (data->disp)
            AmigaVideo_MoveBitmap(csd, data);
    }
}
