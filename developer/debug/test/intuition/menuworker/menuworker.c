/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Open the first menu using real input.device events. Run before opening
    a menu from the mouse or keyboard.
*/

#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/imageclass.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("MENU WORKER FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL worker_exists(void)
{
    BOOL exists;

    Forbid();
    exists = FindTask("Intuition menu handler") != NULL;
    Permit();
    return exists;
}

static BOOL send_event(struct IOStdReq *io, struct InputEvent *event)
{
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = event;
    io->io_Length = sizeof(*event);
    return DoIO((struct IORequest *)io) == 0;
}

static BOOL send_button(struct IOStdReq *io, UWORD code, UWORD qualifier)
{
    struct InputEvent event = {0};

    event.ie_Class = IECLASS_RAWMOUSE;
    event.ie_Code = code;
    event.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | qualifier;
    return send_event(io, &event);
}

static BOOL wait_pick(struct Window *window, UWORD *code)
{
    int tick;

    for (tick = 0; tick < 30; tick++)
    {
        struct IntuiMessage *msg;
        BOOL got_pick = FALSE;

        while ((msg = (struct IntuiMessage *)GetMsg(window->UserPort)))
        {
            if (msg->Class == IDCMP_MENUPICK)
            {
                got_pick = TRUE;
                *code = msg->Code;
            }
            ReplyMsg((struct Message *)msg);
        }

        if (got_pick)
            return TRUE;
        Delay(1);
    }
    return FALSE;
}

/* Compare the popup with the same system image drawn by Intuition
 * outside it, including the corners on either side of a word boundary. */
static BOOL symbol_matches(struct Window *w, struct DrawInfo *di,
                           struct Image *im, WORD x, WORD y)
{
    WORD row, col;
    DrawImageState(w->RPort, im, 160, 48, IDS_NORMAL, di);
    for (row = 0; row < im->Height; ++row)
        for (col = 0; col < im->Width; ++col)
            if (ReadPixel(&w->WScreen->RastPort, x + col, y + row) !=
                ReadPixel(w->RPort, 160 + col, 48 + row))
                return FALSE;
    return TRUE;
}

int main(void)
{
    struct IntuiText text = { .LeftEdge = 12, .IText = "Item" };
    struct MenuItem item = {
        .Width = 96, .Height = 16, .Command = 'I',
        .Flags = ITEMTEXT | ITEMENABLED | CHECKIT | CHECKED | COMMSEQ,
        .ItemFill = &text, .NextSelect = MENUNULL
    };
    struct IntuiText secondText = { .LeftEdge = 3, .IText = "Other" };
    struct MenuItem secondItem = {
        .Width = 57, .Height = 16, .Flags = ITEMTEXT | ITEMENABLED,
        .ItemFill = &secondText, .NextSelect = MENUNULL
    };
    struct Menu second = {
        .LeftEdge = 82, .Width = 64, .Height = 11, .Flags = MENUENABLED,
        .MenuName = "Second", .FirstItem = &secondItem
    };
    struct Menu menu = {
        .LeftEdge = 12, .Width = 60, .Height = 11, .Flags = MENUENABLED,
        .MenuName = "Gap", .FirstItem = &item, .NextMenu = &second
    };
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    struct Window *window = NULL;
    BOOL input_open = FALSE, menu_attached = FALSE, picked;
    UWORD code = MENUNULL;
    struct IEPointerPixel pointer = {0};
    struct InputEvent move = {0};

    if (port)
        io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (io)
        input_open = OpenDevice("input.device", 0, (struct IORequest *)io, 0) == 0;
    if (!check(input_open, "open input.device"))
        goto cleanup;

    window = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 0,
                            WA_Width, 240, WA_Height, 120,
                            WA_Activate, TRUE, WA_Borderless, TRUE, WA_SimpleRefresh, TRUE,
                            WA_IDCMP, IDCMP_MENUPICK, TAG_DONE);
    if (!check(window != NULL, "open the menu window"))
        goto cleanup;

    menu_attached = SetMenuStrip(window, &menu);
    if (!check(menu_attached, "attach the menu strip"))
        goto cleanup;
    check(!worker_exists(), "attaching the menu leaves its worker dormant");

    /* A simple-refresh application should not need to repaint its face
     * when a temporary menu covers it. Paint two marks under the item. */
    SetAPen(window->RPort, 1);
    RectFill(window->RPort, 20, 19, 70, 24);
    pointer.iepp_Screen = window->WScreen;
    pointer.iepp_Position.X = window->LeftEdge + 48;
    pointer.iepp_Position.Y = 4;
    move.ie_Class = IECLASS_NEWPOINTERPOS;
    move.ie_SubClass = IESUBCLASS_PIXEL;
    move.ie_EventAddress = &pointer;
    check(send_event(io, &move), "position the pointer in the window");
    Delay(3);
    check(send_button(io, IECODE_RBUTTON, IEQUALIFIER_RBUTTON), "open the menu");
    Delay(25);
    check((menu.Flags & MIDRAWN) != 0, "menu appears over the window");
    /* In the default 3D menu the bottom rule is at BarHeight. Check
     * that the final p has a solid row below its descender. */
    {
        struct Screen *s = window->WScreen;
        struct RastPort *rp = &s->RastPort;
        WORD left = s->BarHBorder + menu.LeftEdge + 2 * rp->TxWidth;
        WORD y = s->BarHeight - 1;
        WORD col;
        LONG paper = ReadPixel(rp, left + rp->TxWidth + 1, y);
        BOOL gap = TRUE, ink = FALSE;
        for (col = left; col < left + rp->TxWidth; ++col) {
            if (ReadPixel(rp, col, y) != paper) gap = FALSE;
            if (ReadPixel(rp, col, y - 1) != paper) ink = TRUE;
        }
        check(gap && ink, "selected menu title leaves space below the descender");
    }
    /* Compare an unaligned label crossing two word boundaries with
     * the same string rendered by graphics.library next to the popup. */
    {
        struct Screen *s = window->WScreen;
        struct RastPort *rp = window->RPort;
        WORD x = s->BarHBorder + menu.LeftEdge + text.LeftEdge;
        WORD y = s->BarHeight + 1 - menu.JazzY;
        WORD col, row;
        BOOL match = TRUE;

        SetABPenDrMd(rp, text.FrontPen, ReadPixel(&s->RastPort, x - 1, y), JAM2);
        Move(rp, 128, 40 + rp->TxBaseline);
        Text(rp, "Item", 4);
        for (row = 0; row < rp->TxHeight && match; ++row)
            for (col = 0; col < 4 * rp->TxWidth; ++col)
                if (ReadPixel(&s->RastPort, x + col, y + row) !=
                    ReadPixel(rp, 128 + col, 40 + row)) {
                    match = FALSE;
                    break;
                }
        check(match, "menu item matches ordinary text across word boundaries");
    }
    {
        struct Screen *s = window->WScreen;
        struct DrawInfo *di = GetScreenDrawInfo(s);
        if (check(di != NULL, "obtain menu images")) {
            struct Image *tick = di->dri_CheckMark, *key = di->dri_AmigaKey;
            WORD x = s->BarHBorder + menu.LeftEdge;
            WORD y = s->BarHeight + 1 - menu.JazzY;

            check(symbol_matches(window, di, tick, x, y + (item.Height - tick->Height) / 2),
                  "menu tick matches the system checkmark");
            check(symbol_matches(window, di, key,
                  x + item.Width - 6 - key->Width - di->dri_Font->tf_XSize,
                  y + (item.Height - key->Height + 1) / 2),
                  "menu shortcut matches the system keycap");
            FreeScreenDrawInfo(s, di);
        }
    }
    check(ReadPixel(&window->WScreen->RastPort, 54, 22) != 1,
          "item obscures the mark");
    SetAPen(window->RPort, 2);
    RectFill(window->RPort, 60, 19, 70, 24);
    /* Reuse the pull-down at a different width, then return to the
     * first item. The old title and covered drawing must be restored. */
    pointer.iepp_Position.X = 104;
    move.ie_Qualifier = IEQUALIFIER_RBUTTON;
    check(send_event(io, &move), "switch to second menu");
    Delay(25);
    check((second.Flags & MIDRAWN) && !(menu.Flags & MIDRAWN),
          "only second menu is visible");
    check(ReadPixel(&window->WScreen->RastPort, 62, 22) == 2,
          "first menu revealed drawing behind it");
    pointer.iepp_Position.X = 48;
    check(send_event(io, &move), "switch back to first menu");
    Delay(25);
    check((menu.Flags & MIDRAWN) && !(second.Flags & MIDRAWN),
          "first menu is visible again");
    pointer.iepp_Position.Y = 22;
    move.ie_Qualifier = IEQUALIFIER_RBUTTON;
    check(send_event(io, &move), "move to first item");
    Delay(12);
    check(worker_exists(), "first menu interaction started the worker");
    check(send_button(io, IECODE_RBUTTON | IECODE_UP_PREFIX, 0), "release the menu");
    picked = wait_pick(window, &code);
    if (!picked)
    {
        /* Sticky menus stay open after the right-button release. */
        send_button(io, IECODE_LBUTTON, IEQUALIFIER_LEFTBUTTON);
        send_button(io, IECODE_LBUTTON | IECODE_UP_PREFIX, 0);
        picked = wait_pick(window, &code);
    }
    check(picked, "the menu worker closed the menu and posted MENUPICK");

    check(code == FULLMENUNUM(0, 0, NOSUB), "first item selected");
    check(ReadPixel(window->RPort, 54, 22) == 1, "covered pixels restored");
    check(ReadPixel(window->RPort, 62, 22) == 2, "drawing behind menu survives");

cleanup:
    if (menu_attached)
        ClearMenuStrip(window);
    if (window)
        CloseWindow(window);
    if (input_open)
        CloseDevice((struct IORequest *)io);
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("MENU WORKER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
