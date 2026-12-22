/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* After READY, move the mouse, then hold Right and Up in turn on port 2
 * for several frames each. Tap Red, then Blue. Keep the pad idle otherwise. */
#include <aros/debug.h>
#include <devices/gameport.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <exec/errors.h>
#include <proto/dos.h>
#include <proto/exec.h>

static LONG command(struct IOStdReq *io, UWORD cmd, APTR data, ULONG size)
{
    io->io_Command = cmd;
    io->io_Data = data;
    io->io_Length = size;
    return DoIO((struct IORequest *)io);
}

/* Let two timeout events accumulate without a pending read, then check
 * their order, individual frame counts and the end of the event chain. */
static BOOL buffered(struct IOStdReq *io)
{
    struct GamePortTrigger trigger = {0, 3, 1, 1};
    struct InputEvent events[2];
    struct IORequest *request = (struct IORequest *)io;

    if (command(io, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(io, CMD_CLEAR, NULL, 0))
        return FALSE;
    Delay(9);
    io->io_Command = GPD_READEVENT;
    io->io_Data = events;
    io->io_Length = sizeof(events);
    SendIO(request);
    if (!CheckIO(request))
        AbortIO(request);
    if (WaitIO(request) || io->io_Actual != sizeof(events) ||
        events[0].ie_NextEvent != &events[1] || events[1].ie_NextEvent ||
        events[0].ie_TimeStamp.tv_secs != 3 || events[1].ie_TimeStamp.tv_secs != 3)
        return FALSE;

    trigger.gpt_Timeout = 0;
    if (command(io, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(io, CMD_CLEAR, NULL, 0))
        return FALSE;
    io->io_Command = GPD_READEVENT;
    io->io_Data = events;
    io->io_Length = sizeof(events);
    SendIO(request);
    AbortIO(request);
    return WaitIO(request) == IOERR_ABORTED;
}

/* After the button test leave the stick idle, then hold Right, Left,
 * Down and Up for at least ten frames each. */
static BOOL thresholds(struct IOStdReq *io)
{
    struct GamePortTrigger trigger = {0, 0, 0, 0};
    struct IORequest *request = (struct IORequest *)io;
    struct InputEvent event;
    unsigned right = 0, left = 0, down = 0, up = 0, errors = 0;
    BOOL idle;

    if (command(io, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(io, CMD_CLEAR, NULL, 0))
        return FALSE;
    io->io_Command = GPD_READEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    SendIO(request);
    Delay(6);
    idle = !CheckIO(request);
    if (idle) AbortIO(request);
    if (WaitIO(request) != IOERR_ABORTED) idle = FALSE;

    trigger.gpt_XDelta = trigger.gpt_YDelta = 5;
    if (command(io, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(io, CMD_CLEAR, NULL, 0))
        return FALSE;
    io->io_Command = GPD_READEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    SendIO(request);
    bug("RELATIVE JOYSTICK DELTA READY\n");
    for (unsigned tick = 0; tick < 250; ++tick) {
        Delay(1);
        if (!CheckIO(request)) continue;
        if (WaitIO(request) || event.ie_Code != IECODE_NOBUTTON) ++errors;
        else if (event.ie_X == 5 && !event.ie_Y) ++right;
        else if (event.ie_X == -5 && !event.ie_Y) ++left;
        else if (event.ie_Y == 5 && !event.ie_X) ++down;
        else if (event.ie_Y == -5 && !event.ie_X) ++up;
        else ++errors;
        SendIO(request);
    }
    AbortIO(request);
    WaitIO(request);
    bug("RELATIVE JOYSTICK DELTA: idle %ld, R/L/D/U %ld/%ld/%ld/%ld, errors %ld\n",
        (LONG)idle, (LONG)right, (LONG)left, (LONG)down, (LONG)up, (LONG)errors);
    return idle && right >= 2 && left >= 2 && down >= 2 && up >= 2 && !errors;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = NULL;
    struct InputEvent event;
    struct GamePortTrigger trigger = {GPTF_DOWNKEYS | GPTF_UPKEYS, 0, 1, 1};
    BYTE type;
    ULONG right = 0, up = 0, buttons = 0, errors = 0;
    BOOL passed = FALSE;
    static const UWORD codes[] = {IECODE_LBUTTON, IECODE_LBUTTON | IECODE_UP_PREFIX,
                                  IECODE_RBUTTON, IECODE_RBUTTON | IECODE_UP_PREFIX};
    static const UWORD held[] = {IEQUALIFIER_LEFTBUTTON, 0, IEQUALIFIER_RBUTTON, 0};

    if (!port)
        goto done;
    io = (struct IOStdReq *)CreateIORequest(port, sizeof(*io));
    if (!io || OpenDevice("gameport.device", 1, (struct IORequest *)io, 0))
        goto done;
    Forbid();
    if (command(io, GPD_ASKCTYPE, &type, sizeof(type)) || type != GPCT_NOCONTROLLER)
    {
        Permit();
        goto close;
    }
    type = GPCT_RELJOYSTICK;
    LONG result = command(io, GPD_SETCTYPE, &type, sizeof(type));
    Permit();
    if (result)
        goto close;
    if (command(io, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(io, CMD_CLEAR, NULL, 0))
        goto release;

    io->io_Command = GPD_READEVENT;
    io->io_Data = &event;
    io->io_Length = sizeof(event);
    SendIO((struct IORequest *)io);
    bug("RELATIVE JOYSTICK READY\n");
    for (unsigned int tick = 0; tick < 300; ++tick)
    {
        Delay(1);
        if (!CheckIO((struct IORequest *)io))
            continue;
        if (WaitIO((struct IORequest *)io) || event.ie_NextEvent ||
            event.ie_Class != IECLASS_RAWMOUSE || event.ie_SubClass != 1 ||
            !(event.ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE))
            errors++;
        else if (event.ie_Code == IECODE_NOBUTTON && event.ie_X == 1 && event.ie_Y == 0)
            right++;
        else if (event.ie_Code == IECODE_NOBUTTON && event.ie_X == 0 && event.ie_Y == -1)
            up++;
        else if (event.ie_Code == codes[buttons] && !event.ie_X && !event.ie_Y &&
                 event.ie_Qualifier == (IEQUALIFIER_RELATIVEMOUSE | held[buttons]))
        {
            if (++buttons == 4)
            {
                passed = right >= 2 && up >= 2 && !errors && buffered(io) && thresholds(io);
                goto release;
            }
        }
        else
            errors++;
        SendIO((struct IORequest *)io);
    }
    AbortIO((struct IORequest *)io);
    WaitIO((struct IORequest *)io);
release:
    type = GPCT_NOCONTROLLER;
    if (command(io, GPD_SETCTYPE, &type, sizeof(type)))
        passed = FALSE;
close:
    CloseDevice((struct IORequest *)io);
done:
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("RELATIVE JOYSTICK TEST: right %lu up %lu edges %lu errors %lu, %s\n",
        right, up, buttons, errors, passed ? "pass" : "fail");
    return passed ? RETURN_OK : RETURN_FAIL;
}
