/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Overlapping popups must restore a simple-refresh application, including
    changes the application makes while the menus are displayed.
*/
#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
#include <intuition/screens.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("MENU LAYERS FAIL: %s\n", what);
        ++failures;
    }
    return okay;
}

static struct Layer *popup(struct Screen *s, WORD left, WORD top)
{
    return CreateUpfrontLayerTags(&s->LayerInfo, s->RastPort.BitMap,
        left, top, left + 79, top + 39, LAYERSMART,
        LA_BackfillHook, LAYERS_NOBACKFILL, LA_BackupSimple, TRUE, TAG_DONE);
}

int main(void)
{
    struct Screen *s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200,
        SA_Depth, 2, SA_ShowTitle, FALSE, TAG_DONE);
    struct Layer *app = NULL, *first = NULL, *second = NULL;
    struct BitMap *copy = AllocBitMap(32, 16, 2, BMF_CLEAR, s ? s->RastPort.BitMap : NULL);
    struct Region *clip = NewRegion();
    struct Rectangle box = {10, 4, 119, 56};
    struct RastPort rp;

    if (!check(s && copy && clip, "allocate fixtures"))
        goto done;

    app = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                             9, 20, 200, 150, LAYERSIMPLE, NULL);
    if (!check(app != NULL, "open test layer"))
        goto done;

    SetRast(app->rp, 1);
    InitRastPort(&rp);
    rp.BitMap = copy;
    ClipBlit(app->rp, 73, 21, &rp, 0, 0, 16, 8, 0xc0);
    WaitBlit();
    check(ReadPixel(&rp, 6, 3) == 1, "read the uncovered application bitmap");
    first = popup(s, 22, 23);
    if (!check(first != NULL, "open first popup"))
        goto done;
    SetRast(first->rp, 2);
    second = popup(s, 76, 35);
    if (!check(second != NULL, "open overlapping popup"))
        goto done;
    SetRast(second->rp, 3);

    check(OrRectRegion(clip, &box), "create application clip");
    InstallClipRegion(app, clip);
    SetAPen(app->rp, 3);
    RectFill(app->rp, 40, 20, 150, 30);
    SetAPen(app->rp, 2);
    WritePixel(app->rp, 79, 24);
    check(ReadPixel(app->rp, 79, 24) == 2, "read the covered pixel");
    ClipBlit(app->rp, 73, 21, &rp, 0, 0, 16, 8, 0xc0);
    WaitBlit();
    InstallClipRegion(app, NULL);
    check(ReadPixel(&rp, 6, 3) == 2, "copy the covered application bitmap");
    check(ReadPixel(&s->RastPort, 88, 44) == 3, "drawing stays behind both popups");
    DeleteLayer(0, second);
    second = NULL;
    check(ReadPixel(&s->RastPort, 88, 44) == 2, "uncover the first popup");
    DeleteLayer(0, first);
    first = NULL;
    check(ReadPixel(app->rp, 20, 10) == 1, "restore original pixels");
    check(ReadPixel(app->rp, 79, 24) == 2, "restore single pixel");
    check(ReadPixel(app->rp, 45, 24) == 3 && ReadPixel(app->rp, 110, 24) == 3,
          "restore fill across both popups");
    check(ReadPixel(app->rp, 125, 24) == 1, "honor application clipping");

    /* The popup owns its damage and visibility regions until close.
     * Moving it must expose the old contents and clip the resized image. */
    first = popup(s, 22, 23);
    if (!check(first != NULL, "open a movable popup"))
        goto done;
    SetRast(first->rp, 3);
    check(MoveSizeLayer(first, 77, 45, -15, 5), "move and resize popup");
    SetRast(first->rp, 2);
    check(ReadPixel(&s->RastPort, 29, 30) == 1, "restore old popup position");
    check(ReadPixel(&s->RastPort, 163, 112) == 2 &&
          ReadPixel(&s->RastPort, 164, 112) == 1,
          "resized popup ends at its new edge");
    DeleteLayer(0, first);
    first = NULL;
    check(ReadPixel(&s->RastPort, 163, 112) == 1, "restore resized popup area");

    /* The popup spans two surfaces. Both must accept hidden drawing at
     * independent offsets, even if the nearer window closes first. */
    first = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                                32, 24, 96, 95, LAYERSMART, NULL);
    if (!check(first != NULL, "open a second window"))
        goto done;
    SetRast(first->rp, 2);
    second = popup(s, 75, 43);
    if (!check(second != NULL, "cover both windows"))
        goto done;
    SetRast(second->rp, 3);
    SetAPen(first->rp, 1);
    WritePixel(first->rp, 50, 27);
    SetAPen(app->rp, 2);
    WritePixel(app->rp, 112, 31);
    check(ReadPixel(first->rp, 50, 27) == 1 && ReadPixel(app->rp, 112, 31) == 2,
          "each window can read its own hidden pixels");
    check(ReadPixel(&s->RastPort, 82, 51) == 3 && ReadPixel(&s->RastPort, 121, 51) == 3,
          "neither drawing overwrites the popup");
    DeleteLayer(0, first);
    first = NULL;
    check(ReadPixel(&s->RastPort, 121, 51) == 3, "popup survives closing covered window");
    DeleteLayer(0, second);
    second = NULL;
    check(ReadPixel(&s->RastPort, 121, 51) == 2, "surviving window retains its update");
    BeginUpdate(app);
    EndUpdate(app, TRUE);
    app->Flags &= ~LAYERREFRESH;

    /* The ordinary window has no saved pixels behind it. A popup
     * touching its edge must still back up the adjacent visible pixels. */
    first = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                                22, 23, 101, 62, LAYERSMART, NULL);
    if (!check(first != NULL, "open ordinary neighbour"))
        goto done;
    SetRast(first->rp, 2);
    second = popup(s, 102, 23);
    if (!check(second != NULL, "open adjacent popup"))
        goto done;
    SetRast(second->rp, 3);
    SetAPen(app->rp, 2);
    WritePixel(app->rp, 120, 22);
    check(ReadPixel(&s->RastPort, 129, 42) == 3, "popup stays in front");
    DeleteLayer(0, second);
    second = NULL;
    check(ReadPixel(&s->RastPort, 129, 42) == 2, "restore new drawing beside ordinary window");
    check(ReadPixel(&s->RastPort, 140, 42) == 1, "restore original pixels beside ordinary window");
    check(!(app->Flags & LAYERREFRESH), "popup needs no application damage");
    check(ReadPixel(&s->RastPort, 90, 42) == 2, "ordinary neighbour intact");
    DeleteLayer(0, first);
    first = NULL;
    check((app->Flags & LAYERREFRESH) != 0, "ordinary exposure requests refresh");

done:
    if (second) DeleteLayer(0, second);
    if (first) DeleteLayer(0, first);
    if (app) DeleteLayer(0, app);
    if (clip) DisposeRegion(clip);
    if (copy) FreeBitMap(copy);
    if (s) CloseScreen(s);
    bug("MENU LAYERS TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
