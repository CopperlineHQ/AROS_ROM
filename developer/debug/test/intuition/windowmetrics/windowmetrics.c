/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Check the default window decorator with native video modes.
*/
#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/intuition.h>
#include <proto/graphics.h>

static int failures;

static void measure(ULONG id, BOOL tall)
{
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Depth, 2,
                                     SA_Type, CUSTOMSCREEN, TAG_DONE);
    struct Window *w;
    struct Gadget *g;
    BOOL close = FALSE, depth = FALSE, zoom = FALSE;

    if (!s) {
        bug("WINDOW METRICS FAIL: open screen %lx\n", id);
        ++failures;
        return;
    }
    w = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)s, WA_Width, tall ? 129 : 220,
        WA_Height, 100, WA_Title, (IPTR)"Prefs", WA_DragBar, TRUE,
        WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE,
        WA_SizeBRight, TRUE, WA_SizeBBottom, TRUE, TAG_DONE);
    if (!w) {
        bug("WINDOW METRICS FAIL: open window %lx\n", id);
        ++failures;
    } else {
        bug("WINDOW METRICS: mode %lx, title %ld, right %ld, bottom %ld\n",
            id, (LONG)w->BorderTop, (LONG)w->BorderRight, (LONG)w->BorderBottom);
        if (w->BorderTop != s->Font->ta_YSize + (tall ? 3 : 7) ||
            w->BorderRight != (tall ? 18 : 14) ||
            w->BorderBottom != (tall ? 10 : 14)) {
            bug("WINDOW METRICS FAIL: frame dimensions %lx\n", id);
            ++failures;
        }
        for (g = w->FirstGadget; g; g = g->NextGadget) {
            if (!(g->GadgetType & GTYP_SYSGADGET)) continue;
            switch (g->GadgetType & GTYP_SYSTYPEMASK) {
            case GTYP_CLOSE:
                close = g->LeftEdge == 0 && g->Width == (tall ? 20 : g->Height);
                break;
            case GTYP_WDEPTH:
                depth = g->Width == (tall ? 24 : g->Height) &&
                        g->LeftEdge + g->Width == 1;
                break;
            case GTYP_WZOOM:
                zoom = g->Width == (tall ? 24 : g->Height) &&
                       g->LeftEdge + 2 * g->Width == 1;
                break;
            }
        }
        if (!close || !depth || !zoom) {
            bug("WINDOW METRICS FAIL: title buttons %lx\n", id);
            ++failures;
        }
        /* The 129-pixel Prefs drawer has room for five characters
         * between its close and zoom gadgets, even with a scrollbar. */
        if (tall) {
            WORD x, y;
            BOOL ink = FALSE;
            LONG paper = ReadPixel(w->RPort, 70, 3);
            for (y = 1; y < w->BorderTop - 1; ++y)
                for (x = 23 + 4 * 8; x < 23 + 5 * 8; ++x)
                    if (ReadPixel(w->RPort, x, y) != paper)
                        ink = TRUE;
            if (!ink) {
                bug("WINDOW METRICS FAIL: missing final title glyph\n");
                ++failures;
            }
        }
        CloseWindow(w);
    }
    CloseScreen(s);
}

int main(void)
{
    measure(HIRES_KEY, TRUE);
    measure(HIRESLACE_KEY, FALSE);
    measure(LORES_KEY, FALSE);
    bug("WINDOW METRICS TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
