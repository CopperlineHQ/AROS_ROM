/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/rawkeycodes.h>
#include <devices/timer.h>
#include <exec/interrupts.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>

static ULONG failures;
static volatile ULONG samples, times[3];

static void check(BOOL ok, CONST_STRPTR what)
{
    if (!ok) {
        bug("QUICK REPEAT FAIL: %s\n", what);
        failures++;
    }
}

/* No task switch between submitting the request and examining the reply.
 * Allow the old device to finish normally after a failed check. */
static void setting(struct timerequest *req, UWORD command, ULONG micros, BOOL quick)
{
    struct IORequest *io = &req->tr_node;
    struct MsgPort *port = io->io_Message.mn_ReplyPort;
    struct Message *reply;
    BOOL immediate;

    io->io_Command = command;
    req->tr_time.tv_secs = 0;
    req->tr_time.tv_micro = micros;
    Forbid();
    if (quick) {
        io->io_Flags = IOF_QUICK;
        BeginIO(io);
    } else {
        SendIO(io);
    }
    immediate = (io->io_Flags & IOF_QUICK) != 0;
    reply = GetMsg(port);
    Permit();
    if (!immediate && !reply)
        WaitIO(io);

    check(quick ? immediate && !reply : !immediate && reply == &io->io_Message,
          quick ? "BeginIO keeps IOF_QUICK without a reply" : "SendIO replies before returning");
    check(!io->io_Error && !GetMsg(port), "success without an extra reply");
}

static AROS_UFH2(struct InputEvent *, observe,
    AROS_UFHA(struct InputEvent *, chain, A0),
    AROS_UFHA(APTR, unused, A1))
{
    AROS_USERFUNC_INIT
    struct InputEvent **link = &chain;
    while (*link) {
        struct InputEvent *ie = *link;
        if (ie->ie_Class != IECLASS_RAWKEY || (ie->ie_Code & ~IECODE_UP_PREFIX) != RAWKEY_A) {
            link = &ie->ie_NextEvent;
            continue;
        }
        if (ie->ie_Code == RAWKEY_A && samples < 3 &&
            !!(ie->ie_Qualifier & IEQUALIFIER_REPEAT) == (samples != 0)) {
            times[samples] = ie->ie_TimeStamp.tv_secs * 1000000 + ie->ie_TimeStamp.tv_micro;
            samples++;
        }
        *link = ie->ie_NextEvent;
    }
    return chain;
    AROS_USERFUNC_EXIT
}

static void key(struct IOStdReq *io, UWORD code)
{
    struct InputEvent event = {0};
    event.ie_Class = IECLASS_RAWKEY;
    event.ie_Code = code;
    io->io_Command = IND_ADDEVENT;
    io->io_Length = sizeof(event);
    io->io_Data = &event;
    check(!DoIO((struct IORequest *)io) && !(io->io_Flags & IOF_QUICK),
          "raw key is still queued");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct Preferences prefs;
    struct Interrupt handler = {0};
    union { struct timerequest timer; struct IOStdReq input; } req = {0};
    struct IORequest *io = &req.timer.tr_node;

    if (!port)
        return RETURN_FAIL;
    io->io_Message.mn_ReplyPort = port;
    io->io_Message.mn_Length = sizeof(req);
    if (OpenDevice("input.device", 0, io, 0)) {
        DeleteMsgPort(port);
        return RETURN_FAIL;
    }
    GetPrefs(&prefs, sizeof(prefs));
    setting(&req.timer, IND_SETTHRESH, 300000, FALSE);
    setting(&req.timer, IND_SETPERIOD, 200000, TRUE);
    setting(&req.timer, IND_SETTHRESH, 160000, TRUE);
    setting(&req.timer, IND_SETPERIOD, 80000, FALSE);

    handler.is_Code = (APTR)observe;
    handler.is_Node.ln_Pri = 100;
    req.input.io_Data = &handler;
    io->io_Command = IND_ADDHANDLER;
    if (DoIO(io)) {
        check(FALSE, "install observer");
    } else {
        key(&req.input, RAWKEY_A);
        for (int i = 0; i < 50 && samples < 3; ++i)
            Delay(1);
        key(&req.input, RAWKEY_A | IECODE_UP_PREFIX);
        io->io_Command = IND_REMHANDLER;
        req.input.io_Data = &handler;
        check(!DoIO(io), "remove observer");
        check(samples == 3, "key down and two repeats");
        if (samples == 3) {
            ULONG delay = times[1] - times[0], period = times[2] - times[1];
            bug("QUICK REPEAT: delay %lu us, period %lu us\n", delay, period);
            /* The timer runs on VBlank. Allow for frame rounding. */
            check(delay >= 130000 && delay <= 210000, "new repeat delay");
            check(period >= 55000 && period <= 130000, "new repeat interval");
        }
    }

    io->io_Command = IND_SETTHRESH;
    req.timer.tr_time = prefs.KeyRptDelay;
    check(!DoIO(io) && (io->io_Flags & IOF_QUICK), "restore delay with DoIO");
    io->io_Command = IND_SETPERIOD;
    req.timer.tr_time = prefs.KeyRptSpeed;
    check(!DoIO(io) && (io->io_Flags & IOF_QUICK), "restore interval with DoIO");
    CloseDevice(io);
    DeleteMsgPort(port);
    bug("QUICK REPEAT TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
