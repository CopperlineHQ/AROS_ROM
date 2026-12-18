/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A pointer positioned through input.device must come back in the same
 * screen pixels, including on screens with different X and Y resolutions. */
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <graphics/view.h>
#include <graphics/copper.h>
#include <graphics/modeid.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <exec/memory.h>
#include <proto/intuition.h>

static BOOL position(struct IOStdReq *io, struct Screen *screen, WORD x, WORD y)
{
    struct IEPointerPixel pixel = { screen, { x, y } };
    struct InputEvent event = {0};

    event.ie_Class = IECLASS_NEWPOINTERPOS;
    event.ie_SubClass = IESUBCLASS_PIXEL;
    event.ie_Code = IECODE_NOBUTTON;
    event.ie_EventAddress = &pixel;
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    if (DoIO((struct IORequest *)io))
        return FALSE;
    Delay(2);
    bug("PIXEL POINTER: %ld x %ld requested %ld,%ld got %ld,%ld\n",
        (LONG)screen->Width, (LONG)screen->Height, (LONG)x, (LONG)y,
        (LONG)screen->MouseX, (LONG)screen->MouseY);
    return screen->MouseX == x && screen->MouseY == y;
}

/* Word Construction Set writes unqualified raw mouse deltas from its
 * CD32 pad handler. Each write must move the pointer from its last position. */
static BOOL raw_motion(struct IOStdReq *io, struct Screen *screen)
{
    WORD x = screen->MouseX, y = screen->MouseY;

    static const UWORD qualifiers[] = { 0, 0, IEQUALIFIER_LEFTBUTTON, IEQUALIFIER_LSHIFT };

    for (unsigned int i = 0; i < sizeof(qualifiers) / sizeof(qualifiers[0]); i++)
    {
        struct InputEvent event = {0};

        event.ie_Class = IECLASS_RAWMOUSE;
        event.ie_Qualifier = qualifiers[i];
        event.ie_Code = IECODE_NOBUTTON;
        event.ie_X = 6;
        event.ie_Y = -6;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &event;
        io->io_Length = sizeof(event);
        if (DoIO((struct IORequest *)io))
            return FALSE;
        Delay(2);
        if (screen->MouseX <= x || screen->MouseY >= y)
            return FALSE;
        x = screen->MouseX;
        y = screen->MouseY;
    }
    return TRUE;
}

/* A program using PointerTicks to position a pointer on a low-resolution
 * screen must reach the requested pixel even with a large relative move. */
static BOOL calibrated_motion(struct IOStdReq *io, struct Screen *screen)
{
    struct Preferences prefs;
    struct InputEvent event = {0};

    GetPrefs(&prefs, sizeof(prefs));
    if (!position(io, screen, 0, 0))
        return FALSE;
    event.ie_Class = IECLASS_RAWMOUSE;
    event.ie_Code = IECODE_NOBUTTON;
    event.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE;
    event.ie_X = 184 * 2 * prefs.PointerTicks;
    event.ie_Y = 70 * 2 * prefs.PointerTicks;
    io->io_Command = IND_WRITEEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    if (DoIO((struct IORequest *)io))
        return FALSE;
    Delay(2);
    bug("CALIBRATED POINTER: requested 184,70 got %ld,%ld\n",
        (LONG)screen->MouseX, (LONG)screen->MouseY);
    return screen->MouseX == 184 && screen->MouseY == 70;
}

/* A caller-owned screen can start to the left of the monitor default.
 * Compare the actual cursor DMA position with the display window. */
static BOOL cursor_origin(struct Screen *screen)
{
    struct Window *win = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Borderless, TRUE, WA_Activate, TRUE, WA_Width, 320, WA_Height, 200, TAG_DONE);
    UWORD *data = AllocMem(36 * sizeof(*data), MEMF_CHIP | MEMF_CLEAR);
    BOOL passed = FALSE;

    if (win && data)
    {
        struct CopList *list = screen->ViewPort.DspIns;
        data[2] = 0x8000;
        SetPointer(win, data, 16, 16, -5, -6);
        Delay(3);
        for (int i = 0; list && list->CopLStart && i < list->Count; i++)
        {
            UWORD *move = &list->CopLStart[2 * i];
            if (move[0] == 0x8e)
            {
                WORD origin = move[1] & 255;
                WORD cursor = (data[0] & 255) * 2 + (data[1] & 1);
                passed = cursor == origin + screen->MouseX - 5;
                bug("CURSOR ORIGIN: window %ld, pointer %ld, sprite %ld\n",
                    (LONG)origin, (LONG)screen->MouseX, (LONG)cursor);
                break;
            }
        }
        ClearPointer(win);
        WaitTOF();
    }
    if (win)
        CloseWindow(win);
    if (data)
        FreeMem(data, 36 * sizeof(*data));
    return passed;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    ULONG passed = 0;

    if (port)
        io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (io && !OpenDevice("input.device", 0, (struct IORequest *)io, 0))
    {
        for (ULONG i = 0; i < 3; i++)
        {
            struct BitMap bitmap;
            struct Screen *screen;
            ULONG width = i == 2 ? 640 : 320;
            ULONG size = width / 8 * 200;
            UBYTE *planes = NULL;

            /* Compare the normal screen with caller-supplied planar data. */
            if (i)
            {
                planes = AllocMem(size * 2, MEMF_CHIP | MEMF_CLEAR);
                if (!planes)
                    break;
                InitBitMap(&bitmap, 2, width, 200);
                bitmap.Planes[0] = planes;
                bitmap.Planes[1] = planes + size;
            }
            screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN,
                SA_Width, width, SA_Height, 200, SA_Depth, 2,
                SA_DisplayID, i == 2 ? HIRES_KEY : LORES_KEY,
                i ? SA_BitMap : TAG_IGNORE, (IPTR)&bitmap, TAG_DONE);
            if (screen)
            {
                passed += position(io, screen, 160, 100);
                passed += raw_motion(io, screen);
                passed += position(io, screen, 73, 41);
                if (i == 1)
                    passed += calibrated_motion(io, screen);
                if (i == 1)
                    passed += cursor_origin(screen);
                CloseScreen(screen);
            }
            if (planes)
                FreeMem(planes, size * 2);
        }
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("PIXEL POINTER TEST: %lu/11 passed\n", passed);
    return passed == 11 ? RETURN_OK : RETURN_FAIL;
}
