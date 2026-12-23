/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* A pointer positioned through input.device must come back in the same
 * screen pixels, including on screens with different X and Y resolutions. */
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <graphics/view.h>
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
    bug("PIXEL POINTER TEST: %lu/9 passed\n", passed);
    return passed == 9 ? RETURN_OK : RETURN_FAIL;
}
