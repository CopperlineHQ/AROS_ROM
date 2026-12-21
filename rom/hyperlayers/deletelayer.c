/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include <aros/libcall.h>
#include <exec/types.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
#define DEBUG 0
#include <aros/debug.h>
#include "layers_intern.h"
#include "basicfuncs.h"

/*****************************************************************************

    NAME */
#include <proto/layers.h>

        AROS_LH2(LONG, DeleteLayer,

/*  SYNOPSIS */
        AROS_LHA(LONG          , dummy, A0),
        AROS_LHA(struct Layer *, l    , A1),

/*  LOCATION */
        struct LayersBase *, LayersBase, 15, Layers)

/*  FUNCTION
        Deletes the layer. Other layers that were hidden (partially)
        will become visible. If parts of a simple layer become
        visible those parts are added to the damagelist of the
        layer and the LAYERREFRESH flags is set.

    INPUTS
        dummy - nothing special
        LD    - layer to be deleted

    RESULT
        TRUE  - layer was successfully deleted
        FALSE - layer could not be delete (out of memory)

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

    HISTORY
        21-12-26    Skip redundant clipping for fully visible popups.
        21-12-26    Restore intact popup backing in one blit.
        21-12-26    Restore just the area uncovered by a frontmost popup.
        27-11-96    digulla automatically created from
                            layers_lib.fd and clib/layers_protos.h

*****************************************************************************/
{
  AROS_LIBFUNC_INIT

  struct Layer * lparent;
  /*
   * all children must have been destroyed before.
   */
  LockLayers(l->LayerInfo);
  
  if (l != GetFirstFamilyMember(l))
  {
    bug("[Layers] DeleteLayer: There are still children around! Cannot destroy layer %p\n",l);
    UnlockLayers(l->LayerInfo);
    return FALSE;
  }
    
  /* A blended layer hid nothing: nothing to show or backfill behind it */
  if (IS_VISIBLE(l) && !IS_TRANSLUCENT(l))
  {
    if ((IL(l)->intflags & INTFLAG_BACKUP_SIMPLE) && !l->front &&
        l->parent && IS_ROOTLAYER(l->parent) && !l->shaperegion)
    {
      /* Only the area under this topmost popup can be exposed. Each
       * layer gains the part left over after the ones above it, until
       * the whole area is accounted for. Keep unrelated regions intact. */
      struct Layer *below;
      lparent = l->parent;
      RestorePopup(l, LayersBase);
      if (!RectInsideRegion(&l->shape->bounds, l->VisibleRegion))
        AndRegionRegion(l->VisibleRegion, l->shape);
      for (below = l->back; below && !IS_EMPTYREGION(l->shape); below = below->back)
      {
        if (IS_VISIBLE(below) && DO_OVERLAP(&l->shape->bounds, &below->bounds))
        {
          IL(below)->intflags |= INTFLAG_SAVE_COVERED;
          _ShowPartsOfLayer(below, l->shape, LayersBase);
          IL(below)->intflags &= ~INTFLAG_SAVE_COVERED;
        }
        else
          OrRegionRegion(l->shape, below->VisibleRegion);
        if (below == lparent)
          break;
        if (IS_VISIBLE(below))
          ClearRegionRegion(OCCLUDESHAPE(below), l->shape);
      }
    }
    else
    {
      struct Region r;
      InitRegion(&r);
      SetRegion(l->VisibleRegion, &r);
      lparent = _ShowLayersBehind(l, &r, l->shape,
          (IL(l)->intflags & INTFLAG_BACKUP_SIMPLE) ? &l->bounds : &r.bounds,
          NULL, FALSE, LayersBase);
      ClearRegion(&r);
    }

    if (!IS_EMPTYREGION(l->shape))
    {
        D(bug("[Layers] DeleteLayer: lparent: %p, l->parent: %p\n",lparent,l->parent));
      if (lparent && IS_ROOTLAYER(lparent))
        _BackFillRegion(lparent, l->shape, FALSE, LayersBase);
    }
    else
      D(bug("[Layers] DeleteLayer: NOTHING TO CLEAR!\n"));
  }
  
  
  /*
   * Take the layer out of the list
   */
  if (l->front)
    l->front->back = l->back;
  else
    l->LayerInfo->top_layer = l->back;
  
  if (l->back)
    l->back->front = l->front;

  /* The display must drop the surface before it is freed */
  if (IS_COMPOSITED(l) && NULL != LIE(l->LayerInfo))
    LIE(l->LayerInfo)->lie_NumComposited--;
  UPDATE_SURFACES(l->LayerInfo);
  
  UnlockLayers(l->LayerInfo);

  _FreeLayer(l, LayersBase);

  return TRUE;
  
  AROS_LIBFUNC_EXIT
} /* DeleteLayer */
