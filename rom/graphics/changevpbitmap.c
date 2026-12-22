/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Graphics function ChangeVPBitMap()
*/

#include <aros/debug.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <hidd/gfx.h>

#include "graphics_intern.h"
#include "graphics_display.h"
#include "gfxfuncsupport.h"

/*****************************************************************************

    NAME */
#include <proto/graphics.h>

        AROS_LH3(void, ChangeVPBitMap,

/*  SYNOPSIS */
        AROS_LHA(struct ViewPort *, vp, A0),
        AROS_LHA(struct BitMap *, bm, A1),
        AROS_LHA(struct DBufInfo *, db, A2),

/*  LOCATION */
        struct GfxBase *, GfxBase, 157, Graphics)

/*  FUNCTION

    INPUTS
        vp - pointer to a viewport
        bm - pointer to a BitMap structure. This BitMap structure must be of
             the same layout as the one attached to the viewport
             (same depth, alignment and BytesPerRow)
        db - pointer to a DBufInfo

    RESULT

    NOTES
        If the ViewPort cannot be rebuilt with the new BitMap, it keeps the
        old one and no messages are sent: neither BitMap changed state.
        Intuition's ChangeScreenBuffer() then reports failure.

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

    HISTORY
        21-Dec-26 Preserve caller edits on in-place planar flips.
        14-Dec-26 Restore the previous bitmap if MakeVPort fails.
        14-Dec-26 Send no messages if MakeVPort fails.


******************************************************************************/
{
    AROS_LIBFUNC_INIT

    struct ViewPort *vp2;
    struct BitMap *oldbm = vp->RasInfo->BitMap;
    struct CopList *oldDisplay = vp->DspIns;
    BOOL displayed = FALSE;

    /* This is a very basic implementation. Screen refresh is completely not in sync with VBlank.
       The main problem here is that AROS completely misses VBlank interrupt. */

    /* Insert a new bitmap and rebuild the viewport */
    vp->RasInfo->BitMap = bm;
    if (MakeVPort(GfxBase->ActiView, vp) != MVP_OK)
    {
        /* Nothing was flipped, so nothing became safe or displayed. A reply
         * would also queue messages that the caller of a failed
         * ChangeScreenBuffer() does not wait for, and a retry would queue
         * them again. */
        vp->RasInfo->BitMap = oldbm;
        return;
    }

    ObtainSemaphore(GfxBase->ActiViewCprSemaphore);

    if(GfxBase->ActiView) {
        for(vp2 = GfxBase->ActiView->ViewPort; vp2; vp2 = vp2->Next) {
            /* First check if the updated ViewPort is currently on display */
            if(vp2 == vp) {
                if(!(vp2->Modes & VP_HIDE)) {
                    /*
                     * If yes, we need to rebuild driver's display. Look up the driver
                     * and its ViewPorts chain and redisplay it.
                     * We don't check against vpd == NULL because we already know
                     * there's at least one ViewPort (our one) in the chain.
                     */
                    struct ViewPortExtra *vpe = (struct ViewPortExtra *)GfxLookUp(vp);
                    struct monitor_displaydata *mdd =
                        (struct monitor_displaydata *)VPE_DRIVER(vpe);
                    struct HIDD_ViewPortData *vpd = display_FindViewPorts(mdd, GfxBase->ActiView, GfxBase);

                    /* A native planar driver that kept its display list
                     * patched the live addresses during MakeVPort. Do not
                     * implicitly merge a single application View again. */
                    if (!(vpe->Flags & VPXF_NATIVE_PLANAR) || !oldDisplay ||
                        oldDisplay != vp->DspIns || !vp->UCopIns ||
                        !GfxBase->ActiView->LOFCprList ||
                        GfxBase->ActiView->ViewPort != vp || vp->Next)
                    {
                        HIDD_Display_InitViewPorts(mdd->mdisplay.display_obj, vpd, GfxBase->ActiView);
                        display_LoadViewPorts(mdd, vpd, GfxBase->ActiView, GfxBase);
                    }
                    displayed = TRUE;
                }

                break;
            }
        }
    }

    ReleaseSemaphore(GfxBase->ActiViewCprSemaphore);

    if (displayed && db)
        internal_QueueDBufInfo(db, GfxBase);
    else if (db)
    {
        ReplyMsg(&db->dbi_SafeMessage);
        ReplyMsg(&db->dbi_DispMessage);
    }

    AROS_LIBFUNC_EXIT
} /* ChangeVPBitMap */
