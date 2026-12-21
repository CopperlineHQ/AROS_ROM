/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Boot before LoadWB. A title click must not invert the frame or repaint
    unrelated screen gadgets. Moving the pointer still starts a drag.
*/
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

static int failures;

static void check(BOOL ok, const char *what)
{
    if (!ok) {
        bug("WINDOW FOCUS FAIL: %s\n", what);
        ++failures;
    }
}

static void send(struct IOStdReq *io, struct InputEvent *event)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = event;
    io->io_Length = sizeof(*event);
    check(!DoIO((struct IORequest *)io), "send input");
}

static BOOL resized(struct Window *w)
{
    struct IntuiMessage *msg;
    BOOL seen = FALSE;
    while ((msg = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        if (msg->Class == IDCMP_NEWSIZE) seen = TRUE;
        ReplyMsg((struct Message *)msg);
    }
    return seen;
}

static void exercise(struct IOStdReq *io, struct Screen *s, struct Window *w)
{
    struct RastPort *rp = &s->RastPort;
    struct IEPointerPixel pos = {0};
    struct InputEvent move = {0}, button = {0};
    WORD x = w->LeftEdge + 60, y = w->TopEdge;
    WORD dx = s->Width - 5, dy = 3;
    LONG edge = ReadPixel(rp, x, y);
    LONG original = ReadPixel(rp, dx, dy);
    LONG marker = original ^ 1;

    pos.iepp_Screen = s;
    pos.iepp_Position.X = x;
    pos.iepp_Position.Y = y + 4;
    move.ie_Class = IECLASS_NEWPOINTERPOS;
    move.ie_SubClass = IESUBCLASS_PIXEL;
    move.ie_EventAddress = &pos;
    send(io, &move);

    /* A marker inside the screen depth button detects even a redraw
     * which restores the identical button image. */
    SetAPen(rp, marker);
    WritePixel(rp, dx, dy);
    button.ie_Class = IECLASS_RAWMOUSE;
    button.ie_Code = IECODE_LBUTTON;
    button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_LEFTBUTTON;
    send(io, &button);
    Delay(5);
    check(w->Flags & WFLG_WINDOWACTIVE, "click activates the back window");
    check(s->Title && !strcmp((char *)s->Title, "Chip"), "new screen title");
    /* The final p must have ink above the gap and leave the last
     * row of the screen bar clear of its bottom rule. */
    {
        WORD left = s->BarHBorder + 3 * rp->TxWidth;
        WORD col;
        LONG paper = ReadPixel(rp, s->BarHBorder + 40, s->BarHeight - 1);
        BOOL gap = TRUE, ink = FALSE;
        for (col = left; col < left + rp->TxWidth; ++col) {
            if (ReadPixel(rp, col, s->BarHeight - 1) != paper) gap = FALSE;
            if (ReadPixel(rp, col, s->BarHeight - 2) != paper) ink = TRUE;
        }
        check(gap && ink, "screen title leaves space below the descender");
    }
    check(ReadPixel(rp, dx, dy) == marker, "screen depth button untouched");
    check(ReadPixel(rp, x, y) == edge, "no outline before movement");
    SetAPen(rp, original);
    WritePixel(rp, dx, dy);

    button.ie_Code |= IECODE_UP_PREFIX;
    button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    send(io, &button);
    Delay(5);
    check(ReadPixel(rp, x, y) == edge, "no outline after release");

    /* At the top edge the button's shine extends through its right
     * corner. Check the focus repaint against a complete redraw. */
    {
        LONG corner = ReadPixel(w->RPort, 19, 0);
        LONG title = ReadPixel(w->RPort, 100, 4);
        LONG size = ReadPixel(w->RPort, w->Width - 3, w->Height - 3);
        RefreshWindowFrame(w);
        check(corner == ReadPixel(w->RPort, 19, 0) &&
              title == ReadPixel(w->RPort, 100, 4) &&
              size == ReadPixel(w->RPort, w->Width - 3, w->Height - 3),
              "activated title and buttons match a complete refresh");
    }

    button.ie_Code = IECODE_LBUTTON;
    button.ie_Qualifier |= IEQUALIFIER_LEFTBUTTON;
    send(io, &button);
    /* The left rail at x=47 and the right rail at x=240 each
     * straddle a word boundary on their respective moves. */
    {
        WORD left = w->LeftEdge + 27, right = w->LeftEdge + w->Width - 1 + 21;
        WORD row = w->TopEdge + w->Height + 4;
        LONG a = ReadPixel(rp, left, row), b = ReadPixel(rp, left + 1, row);
        LONG c = ReadPixel(rp, right - 1, row), d = ReadPixel(rp, right, row);
        pos.iepp_Position.X += 27;
        pos.iepp_Position.Y += 16;
        move.ie_Qualifier = IEQUALIFIER_LEFTBUTTON;
        send(io, &move);
        Delay(5);
        check(ReadPixel(rp, left, row) == (a ^ 3) && ReadPixel(rp, left + 1, row) == (b ^ 3),
              "both pixels of left outline");
        pos.iepp_Position.X -= 6;
        send(io, &move);
        Delay(5);
        check(ReadPixel(rp, left, row) == a && ReadPixel(rp, left + 1, row) == b,
              "erase previous outline");
        check(ReadPixel(rp, right - 1, row) == (c ^ 3) && ReadPixel(rp, right, row) == (d ^ 3),
              "both pixels of right outline");
    }
    pos.iepp_Position.X += 7;
    send(io, &move);
    Delay(5);
    button.ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX;
    button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    send(io, &button);
    Delay(10);
    check(w->LeftEdge == x - 60 + 28 && w->TopEdge == y + 16,
          "real drag moves the window");

    /* A click alone should only press the size gadget. A real resize
     * must still draw its outline and notify the application. */
    if (ModifyIDCMP(w, IDCMP_NEWSIZE)) {
        WORD width = w->Width, height = w->Height;
        pos.iepp_Position.X = w->LeftEdge + width - 6;
        pos.iepp_Position.Y = w->TopEdge + height - 4;
        move.ie_Qualifier = 0;
        send(io, &move);
        edge = ReadPixel(rp, w->LeftEdge + 60, w->TopEdge);
        button.ie_Code = IECODE_LBUTTON;
        button.ie_Qualifier |= IEQUALIFIER_LEFTBUTTON;
        send(io, &button);
        Delay(5);
        check(ReadPixel(rp, w->LeftEdge + 60, w->TopEdge) == edge, "no size outline on press");
        button.ie_Code |= IECODE_UP_PREFIX;
        button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
        send(io, &button);
        Delay(12);
        check(!resized(w) && w->Width == width && w->Height == height, "ignore a stationary size click");

        button.ie_Code = IECODE_LBUTTON;
        button.ie_Qualifier |= IEQUALIFIER_LEFTBUTTON;
        send(io, &button);
        pos.iepp_Position.X += 12;
        pos.iepp_Position.Y += 8;
        move.ie_Qualifier = IEQUALIFIER_LEFTBUTTON;
        send(io, &move);
        Delay(5);
        check(ReadPixel(rp, w->LeftEdge + 60, w->TopEdge) == (edge ^ 3), "outline on resize");
        button.ie_Code |= IECODE_UP_PREFIX;
        button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
        send(io, &button);
        Delay(20);
        check(resized(w) && w->Width == width + 12 && w->Height == height + 8,
              "resize and notify after movement");
        /* An application waiting for size verification still needs
         * a completion event after replying to the request. */
        if (ModifyIDCMP(w, IDCMP_SIZEVERIFY | IDCMP_NEWSIZE)) {
            struct IntuiMessage *verify;
            button.ie_Code = IECODE_LBUTTON;
            button.ie_Qualifier |= IEQUALIFIER_LEFTBUTTON;
            send(io, &button);
            Delay(5);
            verify = (struct IntuiMessage *)GetMsg(w->UserPort);
            check(verify && verify->Class == IDCMP_SIZEVERIFY, "request size verification");
            if (verify) ReplyMsg((struct Message *)verify);
            Delay(5);
            button.ie_Code |= IECODE_UP_PREFIX;
            button.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
            send(io, &button);
            Delay(20);
            check(resized(w), "complete verified size click");
        } else check(FALSE, "subscribe to size verification");
        ModifyIDCMP(w, 0);
    } else check(FALSE, "subscribe to size changes");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(*io)) : NULL;
    struct Screen *s = OpenScreenTags(NULL, SA_DisplayID, HIRES_KEY, SA_Depth, 2,
        SA_Type, CUSTOMSCREEN, SA_Title, (IPTR)"Default", TAG_DONE);
    struct Window *a = NULL, *b = NULL;

    if (s && io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0)) {
        a = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)s, WA_Left, 20, WA_Top, 30,
            WA_Width, 200, WA_Height, 90, WA_DragBar, TRUE, WA_Activate, TRUE,
            WA_MaxWidth, 500, WA_MaxHeight, 160,
            WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE,
            WA_SizeBRight, TRUE, WA_SizeBBottom, TRUE,
            WA_Title, (IPTR)"One", WA_ScreenTitle, (IPTR)"Chip", TAG_DONE);
        b = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)s, WA_Left, 290, WA_Top, 40,
            WA_Width, 200, WA_Height, 90, WA_DragBar, TRUE, WA_Activate, TRUE,
            WA_CloseGadget, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE,
            WA_SizeBRight, TRUE, WA_SizeBBottom, TRUE,
            WA_Title, (IPTR)"Two", WA_ScreenTitle, (IPTR)"A longer title", TAG_DONE);
        Delay(15);
        check(a && b && (b->Flags & WFLG_WINDOWACTIVE), "initial focus");
        if (a && b) exercise(io, s, a);
        if (b) CloseWindow(b);
        if (a) CloseWindow(a);
        CloseDevice((struct IORequest *)io);
    } else check(FALSE, "screen and input.device");

    if (s) CloseScreen(s);
    if (io) DeleteIORequest((struct IORequest *)io);
    if (port) DeleteMsgPort(port);
    bug("WINDOW FOCUS TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
