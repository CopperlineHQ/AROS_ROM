/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* CDTV player services used by disc startup programs and film players. */
#include <aros/libcall.h>
#include <devices/gameport.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <exec/execbase.h>
#include <graphics/monitor.h>
#include <proto/exec.h>

#define JOYMOUSE "CDTV JoyMouse"
#define REQUEST(io) ((struct IORequest *)&(io))

static LONG command(struct IOStdReq *io, UWORD cmd, APTR data, ULONG size)
{
    io->io_Command = cmd;
    io->io_Data = data;
    io->io_Length = size;
    return DoIO((struct IORequest *)io);
}

AROS_LH1(void, FillCDTVPrefs, AROS_LHA(UWORD *, prefs, A0),
    struct Library *, base, 9, PlayerPrefs)
{
    AROS_LIBFUNC_INIT

    struct MsgPort *port = CreateMsgPort();
    BOOL read = FALSE;

    if (port) {
        struct IOStdReq io = {0};
        io.io_Message.mn_ReplyPort = port;
        io.io_Message.mn_Length = sizeof(io);
        if (!OpenDevice("bookmark.device", 0x10001, REQUEST(io), 0)) {
            read = !command(&io, CMD_READ, prefs, 12) && io.io_Actual == 12;
            CloseDevice(REQUEST(io));
        }
        DeleteMsgPort(port);
    }
    if (!read) {
        prefs[0] = STANDARD_VIEW_X;
        prefs[1] = STANDARD_VIEW_Y;
        prefs[2] = SysBase->VBlankFrequency == 60 ? 1 : 2;
        prefs[3] = 0x7fff;
        prefs[4] = 7;
        prefs[5] = 0;
    }

    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, SafeWaitIO, AROS_LHA(struct IORequest *, io, A0),
    struct Library *, base, 15, PlayerPrefs)
{
    AROS_LIBFUNC_INIT

    /* OpenDevice may mark even an unused request NT_REPLYMSG. Only
     * collect a reply that belongs to this port, or wait for pending I/O. */
    struct Message *msg = &io->io_Message;
    BOOL pending;

    Disable();
    pending = msg->mn_Node.ln_Type == NT_MESSAGE;
    if (msg->mn_Node.ln_Type == NT_REPLYMSG && msg->mn_ReplyPort) {
        struct Message *item;
        ForeachNode(&msg->mn_ReplyPort->mp_MsgList, item) {
            if (item == msg) {
                pending = TRUE;
                break;
            }
        }
    }
    Enable();
    if (pending)
        WaitIO(io);
    return io->io_Error;

    AROS_LIBFUNC_EXIT
}

/* Disc startup code calls this reserved SDK slot with no arguments.
 * The observable return value on CD32 is zero. */
AROS_LH0(LONG, PlayerPrefsReserved4, struct Library *, base, 24, PlayerPrefs)
{
    AROS_LIBFUNC_INIT
    return 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, SafeDoIO, AROS_LHA(struct IORequest *, io, A0),
    struct Library *, base, 43, PlayerPrefs)
{
    AROS_LIBFUNC_INIT
    /* SafeWaitIO checks membership, so a reply consumed by DoIO is safe. */
    return DoIO(io);
    AROS_LIBFUNC_EXIT
}

/* The relative joystick driver already supplies mouse button transitions,
 * motion and the source unit. Forward these events through input.device. */
static void joyMouse(IPTR arg)
{
    struct Message *startup = (APTR)arg;
    struct Library *lib = OpenLibrary("playerprefs.library", 0);
    struct MsgPort *port = CreateMsgPort();
    struct MsgPort *control = CreateMsgPort();
    struct IOStdReq joy = {0}, input;
    struct GamePortTrigger trigger = {GPTF_DOWNKEYS | GPTF_UPKEYS, 0, 1, 1};
    struct InputEvent event;
    BYTE type;
    BOOL active = TRUE;
    struct Message *quit = NULL;

    if (!lib || !port || !control)
        goto done;
    joy.io_Message.mn_ReplyPort = port;
    joy.io_Message.mn_Length = sizeof(joy);
    input = joy;
    if (OpenDevice("input.device", 0, REQUEST(input), 0))
        goto done;
    if (OpenDevice("gameport.device", 1, REQUEST(joy), 0))
        goto closeInput;
    Forbid();
    BOOL available = !command(&joy, GPD_ASKCTYPE, &type, sizeof(type)) &&
                     type == GPCT_NOCONTROLLER;
    type = GPCT_RELJOYSTICK;
    BOOL claimed = available && !command(&joy, GPD_SETCTYPE, &type, sizeof(type));
    Permit();
    if (!claimed)
        goto closeJoy;
    if (command(&joy, GPD_SETTRIGGER, &trigger, sizeof(trigger)) ||
        command(&joy, CMD_CLEAR, NULL, 0))
        goto release;

    control->mp_Node.ln_Name = JOYMOUSE;
    AddPort(control);
    startup->mn_Length = 1;
    ReplyMsg(startup);
    startup = NULL;

    joy.io_Command = GPD_READEVENT;
    joy.io_Data = &event;
    joy.io_Length = sizeof(event);
    SendIO(REQUEST(joy));
    while (!quit) {
        struct Message *msg;
        Wait((1UL << port->mp_SigBit) | (1UL << control->mp_SigBit));
        while ((msg = GetMsg(control))) {
            if (!msg->mn_Length && !quit) {
                RemPort(control);
                quit = msg;
            } else {
                active = msg->mn_Length == 2;
                ReplyMsg(msg);
            }
        }
        if (!quit && CheckIO(REQUEST(joy))) {
            if (!WaitIO(REQUEST(joy)) && active)
                command(&input, IND_WRITEEVENT, &event, sizeof(event));
            SendIO(REQUEST(joy));
        }
    }
    AbortIO(REQUEST(joy));
    WaitIO(REQUEST(joy));
release:
    type = GPCT_NOCONTROLLER;
    command(&joy, GPD_SETCTYPE, &type, sizeof(type));
closeJoy:
    CloseDevice(REQUEST(joy));
closeInput:
    CloseDevice(REQUEST(input));
done:
    if (control)
        DeleteMsgPort(control);
    if (port)
        DeleteMsgPort(port);
    if (lib)
        CloseLibrary(lib);
    if (startup)
        ReplyMsg(startup);
    if (quit)
        ReplyMsg(quit);
}

AROS_LH0(LONG, InstallJoyMouse, struct Library *, base, 44, PlayerPrefs)
{
    AROS_LIBFUNC_INIT

    struct Message startup = {0};
    struct MsgPort *port = CreateMsgPort();

    if (!port)
        return 0;
    startup.mn_ReplyPort = port;
    Forbid();
    if (FindPort(JOYMOUSE))
        startup.mn_Length = 1;
    else if (NewCreateTask(TASKTAG_PC, joyMouse, TASKTAG_ARG1, &startup,
                           TASKTAG_NAME, JOYMOUSE, TASKTAG_PRI, 5,
                           TASKTAG_STACKSIZE, 2048, TAG_END)) {
        WaitPort(port);
        GetMsg(port);
    }
    Permit();
    DeleteMsgPort(port);
    return startup.mn_Length;

    AROS_LIBFUNC_EXIT
}
