/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include "graphics_intern.h"

/*****************************************************************************

    NAME */

#include <graphics/view.h>
#include <proto/exec.h>

    AROS_LH1(VOID, FreeDBufInfo,

/*  SYNOPSIS */

        AROS_LHA(struct DBufInfo *, db, A1),

/*  LOCATION */

        struct GfxBase *, GfxBase, 162, Graphics)

/*  FUNCTION

    Frees structure allocated with AllocDBufInfo().

    INPUTS

    db - DBufInfo structure allocated by AllocDBufInfo(), or NULL.
         Passing NULL has no effect.

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO

    AllocDBufInfo(), ChangeVPBitMap()

    INTERNALS

    HISTORY
        14-Dec-26 Cancel pending vertical blank replies before freeing db.

******************************************************************************/

{
    AROS_LIBFUNC_INIT

    struct DBufInfo *current, *previous = NULL;

    if (!db)
        return;

    /* ChangeVPBitMap may still have both embedded messages queued for
     * the next vertical blank when a player stops mid-frame. */
    Disable();
    current = PrivGBase(GfxBase)->dbuf_pending;
    while (current && current != db)
    {
        previous = current;
        current = current->dbi_Link1;
    }
    if (current)
    {
        if (previous)
            previous->dbi_Link1 = db->dbi_Link1;
        else
            PrivGBase(GfxBase)->dbuf_pending = db->dbi_Link1;
    }
    Enable();

    FreeMem(db, sizeof(struct DBufInfo));

    AROS_LIBFUNC_EXIT
} /* FreeDBufInfo */

