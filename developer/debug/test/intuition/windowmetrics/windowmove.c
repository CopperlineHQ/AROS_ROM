/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check overlapping moves against the displayed pixels and the contents
    of smart-refresh windows obscured by the moving window.
*/
#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <intuition/screens.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("WINDOW MOVE FAIL: %s\n", what);
        ++failures;
    }
    return okay;
}

int main(void)
{
    static const WORD positions[][2] = {
        {70, 50}, {77, 50}, {60, 50}, {60, 63}, {59, 62},
        {96, 85}, {14, 24}, {210, 105}, {70, 50}
    };
    struct Screen *s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200,
        SA_Depth, 2, SA_ShowTitle, FALSE, TAG_DONE);
    struct Layer *base = NULL, *middle = NULL, *top = NULL;
    int i, x, y;

    if (!check(s != NULL, "open screen"))
        goto done;
    base = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                               0, 15, 319, 190, LAYERSMART, NULL);
    if (!check(base != NULL, "open background"))
        goto done;
    SetRast(base->rp, 1);
    middle = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                                49, 40, 205, 95, LAYERSMART, NULL);
    if (!check(middle != NULL, "open middle window"))
        goto done;
    SetRast(middle->rp, 2);
    top = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                             70, 50, 152, 103, LAYERSMART, NULL);
    if (!check(top != NULL, "open moving window"))
        goto done;
    SetRast(top->rp, 3);
    SetAPen(top->rp, 0);
    RectFill(top->rp, 2, 1, 21, 22);
    WaitBlit();
    SetAPen(middle->rp, 0);
    WritePixel(middle->rp, 40, 23);
    SetAPen(base->rp, 0);
    WritePixel(base->rp, 89, 48);
    WaitBlit();

    check(ReadPixel(middle->rp, 40, 23) == 0, "write behind moving window");
    check(ReadPixel(base->rp, 89, 48) == 0, "write behind both windows");
    for (i = 1; i < sizeof(positions) / sizeof(positions[0]); ++i)
    {
        WORD left = positions[i][0], up = positions[i][1];
        check(MoveSizeLayer(top, left - positions[i-1][0], up - positions[i-1][1], 0, 0),
              "move window");
        WaitBlit();
        for (y = up; y < up + 54; y += 53)
            for (x = left; x < left + 83; x += 82)
                check(ReadPixel(&s->RastPort, x, y) == 3, "preserve all four corners");
        check(ReadPixel(&s->RastPort, left + 2, up + 1) == 0 &&
              ReadPixel(&s->RastPort, left + 22, up + 1) == 3, "preserve shifted edge");
        for (y = 23; y <= 160; y += 10)
            for (x = 10; x <= 300; x += 13)
            {
                if (x >= left && x < left + 83 && y >= up && y < up + 54)
                    continue;
                check(ReadPixel(&s->RastPort, x, y) ==
                    ((x >= 49 && x <= 205 && y >= 40 && y <= 95) ? 2 : 1),
                    "restore exposed background");
            }
        check(ReadPixel(middle->rp, 40, 23) == 0, "retain drawing behind moving window");
        check(ReadPixel(base->rp, 89, 48) == 0, "retain drawing behind both windows");
    }

    /* Move the middle window without bringing it to the front. Its
     * concealed marker becomes visible, then passes back under the
     * stationary window. The desktop has a different marker at the
     * same screen position. */
    check(MoveSizeLayer(middle, 64, 24, 0, 0), "move behind another window");
    check(ReadPixel(&s->RastPort, 153, 87) == 0, "uncover the moving marker");
    check(ReadPixel(&s->RastPort, 153, 88) == 2, "preserve adjacent content");
    check(ReadPixel(&s->RastPort, 98, 80) == 3, "leave foreground in place");
    check(ReadPixel(&s->RastPort, 73, 52) == 0, "leave foreground detail in place");
    check(ReadPixel(&s->RastPort, 62, 45) == 1, "restore old background");
    check(ReadPixel(&s->RastPort, 255, 115) == 2, "cover new background");

    SetAPen(middle->rp, 1);
    WritePixel(middle->rp, 5, 7);
    check(ReadPixel(middle->rp, 5, 7) == 1, "write to newly hidden content");
    check(MoveSizeLayer(middle, -58, 0, 0, 0), "horizontal move behind window");
    check(ReadPixel(&s->RastPort, 60, 71) == 1, "reveal hidden write after shift");
    check(ReadPixel(&s->RastPort, 61, 71) == 2, "horizontal move preserves neighbors");
    check(ReadPixel(&s->RastPort, 95, 87) == 3, "foreground still covers marker");
    check(ReadPixel(middle->rp, 40, 23) == 0, "read marker under foreground");
    check(MoveSizeLayer(middle, 105, -40, 0, 0), "move completely clear");
    check(ReadPixel(&s->RastPort, 200, 47) == 0, "uncover original marker again");
    check(MoveSizeLayer(middle, -111, 16, 0, 0), "move back under window");
    DeleteLayer(0, top);
    top = NULL;
    check(ReadPixel(&s->RastPort, 89, 63) == 0, "restore hidden marker on close");
    check(ReadPixel(&s->RastPort, 90, 63) == 2, "restore covered window on close");
    check(ReadPixel(&s->RastPort, 75, 100) == 1, "restore desktop below both windows");

    /* Moving entirely out of sight produces an empty visible region.
     * Writing while covered must survive another move and a close. */
    top = CreateUpfrontLayer(&s->LayerInfo, s->RastPort.BitMap,
                             40, 30, 230, 105, LAYERSMART, NULL);
    if (!check(top != NULL, "cover whole middle window"))
        goto done;
    SetRast(top->rp, 3);
    check(MoveSizeLayer(middle, 4, 6, 0, 0), "move while completely covered");
    check(ReadPixel(&s->RastPort, 93, 69) == 3, "keep cover intact");
    SetAPen(middle->rp, 0);
    WritePixel(middle->rp, 125, 12);
    check(ReadPixel(middle->rp, 125, 12) == 0, "write while completely covered");
    check(MoveSizeLayer(middle, 70, 0, 0, 0), "emerge from behind cover");
    check(ReadPixel(&s->RastPort, 248, 58) == 0, "reveal write outside cover");
    check(ReadPixel(&s->RastPort, 249, 58) == 2, "reveal original pixels outside cover");
    DeleteLayer(0, top);
    top = NULL;
    check(ReadPixel(&s->RastPort, 163, 69) == 0, "reveal marker inside cover");

done:
    if (top) DeleteLayer(0, top);
    if (middle) DeleteLayer(0, middle);
    if (base)
    {
        check(ReadPixel(&s->RastPort, 89, 63) == 0, "restore after close");
        DeleteLayer(0, base);
    }
    if (s) CloseScreen(s);
    bug("WINDOW MOVE TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
