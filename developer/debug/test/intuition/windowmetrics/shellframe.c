/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Open the same scrollback console unit used by the Shell. Exercise
    its right-hand frame before and after a resize and focus switch.
*/
#include <aros/debug.h>
#include <devices/conunit.h>
#include <dos/dos.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <intuition/extensions.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("SHELL FRAME FAIL: %s\n", what);
        ++failures;
    }
}

static void check_frame(struct Window *w, struct DrawInfo *di)
{
    struct Gadget *g;
    WORD x = w->Width - w->BorderRight, y = w->Height - 10;
    UWORD shadow = di->dri_Pens[SHADOWPEN], shine = di->dri_Pens[SHINEPEN];
    BOOL enclosed = TRUE, filled = FALSE;
    WORD row, col, arrows = 0;

    for (g = w->FirstGadget; g; g = g->NextGadget) {
        struct Image *im;
        if ((g->GadgetType & GTYP_GTYPEMASK) != GTYP_BOOLGADGET ||
            !(g->Activation & GACT_RIGHTBORDER)) continue;
        ++arrows;
        im = g->GadgetRender;
        check(im && im->Width == g->Width && g->Width == w->BorderRight &&
              im->Height == g->Height && g->Height == 11,
              "arrow image covers its hit box and matches the resize column");
        row = w->Height - 1 + g->TopEdge + g->Height / 2;
        check(ReadPixel(w->RPort, x + w->BorderRight - 1, row) == shadow,
              "right bevel reaches the window edge");
    }
    check(arrows == 2, "both arrow buttons present");

    /* No white fill may start before the diagonal outline. */
    for (row = y + 1; row < w->Height - 1; ++row) {
        BOOL outline = FALSE;
        for (col = x + 1; col < w->Width - 1; ++col) {
            LONG pen = ReadPixel(w->RPort, col, row);
            if (pen == shadow) outline = TRUE;
            if (pen == shine) {
                if (!outline) enclosed = FALSE;
                filled = TRUE;
            }
        }
    }
    check(filled && enclosed, "resize triangle fill stays inside the diagonal");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(*io)) : NULL;
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2,
                                     SA_Type, CUSTOMSCREEN, TAG_DONE);
    struct DrawInfo *di = s ? GetScreenDrawInfo(s) : NULL;
    struct Window *w = s ? OpenWindowTags(NULL, WA_CustomScreen, (IPTR)s,
        WA_Left, 13, WA_Top, 20, WA_Width, 340, WA_Height, 140,
        WA_Title, (IPTR)"Console", WA_DragBar, TRUE, WA_Activate, TRUE,
        WA_SizeGadget, TRUE, WA_SizeBRight, TRUE, WA_CloseGadget, TRUE,
        WA_DepthGadget, TRUE, WA_ExtraTitlebarGadgets, ETG_ICONIFY,
        WA_MinWidth, 160, WA_MinHeight, 80, WA_MaxWidth, ~0,
        WA_MaxHeight, ~0, TAG_DONE) : NULL;

    check(w && di && io, "setup");
    if (w && di && io) {
        io->io_Data = w;
        io->io_Length = sizeof(*w);
        if (!OpenDevice("console.device", CONU_SNIPMAP, (struct IORequest *)io, 0)) {
            Delay(15);
            check_frame(w, di);
            SizeWindow(w, -53, -20);
            Delay(15);
            check(w->Width == 287, "window resized");
            /* A marker in the gap beside the track distinguishes a
             * colour-only focus change from clearing the entire frame. */
            SetAPen(w->RPort, di->dri_Pens[SHADOWPEN]);
            WritePixel(w->RPort, w->Width - 2, 35);
            ActivateWindow(NULL);
            Delay(15);
            check(!(w->Flags & WFLG_WINDOWACTIVE), "window deactivated");
            check(ReadPixel(w->RPort, w->Width - 2, 35) == di->dri_Pens[SHADOWPEN],
                  "focus change preserves the frame without clearing it");
            check(ReadPixel(w->RPort, w->Width - 2, 36) == di->dri_Pens[BACKGROUNDPEN],
                  "inactive frame has the background colour");
            ActivateWindow(w);
            Delay(15);
            check(w->Flags & WFLG_WINDOWACTIVE, "window reactivated");
            check(ReadPixel(w->RPort, w->Width - 2, 36) == di->dri_Pens[FILLPEN],
                  "activated frame has the fill colour");
            check_frame(w, di);
            CloseDevice((struct IORequest *)io);
        } else check(FALSE, "open scrollback console");
    }
    if (w) CloseWindow(w);
    if (di) FreeScreenDrawInfo(s, di);
    if (s) CloseScreen(s);
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    bug("SHELL FRAME TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
