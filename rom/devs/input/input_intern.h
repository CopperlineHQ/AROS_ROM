/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Internal definitions for the input.device
*/

#ifndef INPUT_INTERN_H
#define INPUT_INTERN_H

#ifndef AROS_LIBCALL_H
#   include <aros/libcall.h>
#endif
#ifndef EXEC_EXECBASE_H
#   include <exec/execbase.h>
#endif
#ifndef EXEC_DEVICES_H
#   include <exec/devices.h>
#endif
#ifndef DOS_DOS_H
#   include <dos/dos.h>
#endif
#ifndef EXEC_SEMAPHORES_H
#   include <exec/semaphores.h>
#endif
#include <devices/input.h>
#ifdef INPUT_WATCH_WORKER
#include <utility/hooks.h>
#include <exec/interrupts.h>
#endif
#ifndef DEVICES_INPUTEVENT_H
#   include <devices/inputevent.h>
#endif
#ifndef DEVICES_TIMER_H
#   include <devices/timer.h>
#endif

/* Size of the input device's stack. Input handlers run on it, so it
 * keeps generous headroom over the measured peak (under 1 KB on m68k);
 * Kickstart gives its input.device task 4 KB and handlers are expected
 * to be frugal, so use the same size after measuring a peak below 1 KB. */
#ifdef __mc68000
#define IDTASK_STACKSIZE    	    4096
#else
#define IDTASK_STACKSIZE    	    (AROS_STACKSIZE + 10240)
#endif

/* Priority of the input.device task */
#define IDTASK_PRIORITY     	    20

/* Default key repeat threshold/interval in 1/50 secs */

#define DEFAULT_KEY_REPEAT_THRESHOLD 25
#define DEFAULT_KEY_REPEAT_INTERVAL  2

struct inputbase
{
    struct InputDevice pub;

    /* The stuff below will never get deallocated, since
     ** input device is never removed, once it's initialized.
     */
    struct Task *InputTask;
    struct MsgPort *CommandPort;
    struct MinList HandlerList;
    struct InputEvent *EventQueueHead;
    struct InputEvent *EventQueueTail;
    struct timeval KeyRepeatThreshold;
    struct timeval KeyRepeatInterval;
    ULONG ResetSig;
    UWORD ActQualifier;
    UBYTE Prev1DownCode;
    UBYTE Prev1DownQual;
    UBYTE Prev2DownCode;
    UBYTE Prev2DownQual;
    BOOL Stopped;
#ifdef INPUT_WATCH_WORKER
    struct Hook WorkerHook;
    struct MsgPort *WorkerPorts[4];
    struct Interrupt ResetHandler;
#endif
#ifdef AMIGA_BOOT_CONSOLE
    void (*BootConsolePump)(APTR, struct ExecBase *);
    APTR BootConsoleState;
#endif
};

#ifdef INPUT_QUICK_REPEAT
#include <quickrepeat.h>
#else
/* Both reads and writes run in the input task. */
#define CopyRepeatTime(to, from) (*(to) = *(from))
#endif

static inline void SetRepeatTime(struct inputbase *base, const struct timerequest *req)
{
    struct timeval *setting = req->tr_node.io_Command == IND_SETTHRESH
        ? &base->KeyRepeatThreshold : &base->KeyRepeatInterval;
    CopyRepeatTime(setting, &req->tr_time);
}

/* Prototypes */
VOID ProcessEvents(struct inputbase *InputDevice);
struct Task *CreateInputTask(APTR taskparams,
    struct inputbase *InputDevice);
VOID AddEQTail(struct InputEvent *ie, struct inputbase *InputDevice);
struct InputEvent *GetEventsFromQueue(struct inputbase *InputDevice);
BOOL IsQualifierKey(UWORD key);
BOOL IsRepeatableKey(UWORD key);

#endif /* INPUT_INTERN_H */
