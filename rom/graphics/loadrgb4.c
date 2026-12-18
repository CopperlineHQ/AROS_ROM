/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/
#include <aros/debug.h>
#include "gfxfuncsupport.h"
#include "gfxplanar.h"
#include "color_support.h"

/*****************************************************************************

    NAME */
        #include <proto/graphics.h>

        AROS_LH3(void, LoadRGB4,

/*  SYNOPSIS */
        AROS_LHA(struct ViewPort *, vp, A0),
        AROS_LHA(UWORD           *, colors, A1),
        AROS_LHA(WORD             , count, D0),

/*  LOCATION */
        struct GfxBase *, GfxBase, 32, Graphics)

/*  FUNCTION
        Load RGB color values from table.

    INPUTS
        vp     - ViewPort
        colors - pointer to table of RGB values (0...15)
                        background--  0x0RGB
                        color1    --  0x0RGB
                        color2    --  0x0RGB
                        ...
        count   - number of UWORDs in the table

    RESULT

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO
        LoadRGB32()

    INTERNALS

    HISTORY
        18-Dec-26 Forward packed palettes without allocating in VBlank.

*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    HIDDT_Color *hidd_colors;
    WORD t;

    if(!vp)
        return;

    ASSERT_VALID_PTR(vp);
    ASSERT_VALID_PTR(colors);

    if (count <= 0)
        return;

    /* Classic applications animate the palette from interrupt servers.
     * Pass the packed table directly when the display supports it. */
    struct ViewPortExtra *vpe = vp->ColorMap ? vp->ColorMap->cm_vpe : NULL;
    if (!vpe)
        vpe = (struct ViewPortExtra *)GfxLookUp(vp);
    if (vpe && (vpe->Flags & VPXF_NATIVE_PLANAR) && VPE_DATA(vpe))
    {
        const struct NativePlanarOps *planar = VPE_DRIVER(vpe)->display_cfg->drv_planar;
        if (planar->colors4)
        {
            for (t = 0; t < count; t++)
            {
                UWORD rgb = colors[t];
                color_set(vp->ColorMap, t, ((rgb >> 8) & 15) * 17,
                          ((rgb >> 4) & 15) * 17, (rgb & 15) * 17);
            }
            planar->colors4(planar->context, VPE_DATA(vpe), colors, count);
            return;
        }
    }

    hidd_colors = AllocMem((ULONG)count * sizeof(*hidd_colors), MEMF_PUBLIC);
    if (!hidd_colors)
    {
        for (t = 0; t < count; t++)
        {
            ULONG red   = (colors[t] & 0xF00) >> 8;
            ULONG green = (colors[t] & 0x0F0) >> 4;
            ULONG blue  = colors[t] & 0x00F;

            SetRGB32(vp, t, red   * 0x11111111,
                     green * 0x11111111,
                     blue  * 0x11111111);
        }
    }
    else
    {
        for (t = 0; t < count; t++)
        {
            ULONG red   = ((colors[t] & 0xF00) >> 8) * 0x11111111;
            ULONG green = ((colors[t] & 0x0F0) >> 4) * 0x11111111;
            ULONG blue  =  (colors[t] & 0x00F)       * 0x11111111;

            if (vp->ColorMap)
                SetRGB32CM(vp->ColorMap, t, red, green, blue);

            hidd_colors[t].red = red >> 16;
            hidd_colors[t].green = green >> 16;
            hidd_colors[t].blue = blue >> 16;
            hidd_colors[t].alpha = 0xFFFF;  /* pens are opaque */
        }

        internal_SetRGB32Colors(vp, hidd_colors, 0, count, GfxBase);
        FreeMem(hidd_colors, (ULONG)count * sizeof(*hidd_colors));
    }

    AROS_LIBFUNC_EXIT

} /* LoadRGB4 */
