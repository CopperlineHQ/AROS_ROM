/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/asmcall.h>
#include <aros/symbolsets.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <exec/memory.h>
#include <hardware/intbits.h>
#include <libraries/lowlevel.h>
#include <proto/input.h>
#include <proto/lowlevel.h>

#include "lowlevel_intern.h"

#define CONTROL_COUNT 11

struct CreateKeys
{
    struct Interrupt vblank;
    struct Interrupt reply;
    struct InputEvent event;
    UWORD users[2];
    UWORD sampled[2];
    UWORD sent[2];
    UWORD repeat[2];
    UBYTE held[2][CONTROL_COUNT];
    BOOL busy;
};

/* Low four bits are directions, followed by the seven controller buttons. */
static const UBYTE codes[CONTROL_COUNT] = {
    RAWKEY_PORT0_JOY_RIGHT, RAWKEY_PORT0_JOY_LEFT,
    RAWKEY_PORT0_JOY_DOWN, RAWKEY_PORT0_JOY_UP,
    RAWKEY_PORT0_BUTTON_PLAY, RAWKEY_PORT0_BUTTON_REVERSE,
    RAWKEY_PORT0_BUTTON_FORWARD, RAWKEY_PORT0_BUTTON_GREEN,
    RAWKEY_PORT0_BUTTON_YELLOW, RAWKEY_PORT0_BUTTON_RED,
    RAWKEY_PORT0_BUTTON_BLUE
};

/* The CD32 starts repeating after about 29 vertical blanks. Each held
 * control then contributes at most one repeat per frame. */
#define REPEAT_DELAY 29

/* The input request and port are unused after installing the library's
 * input handler. Send one edge at a time. Its reply drives the remaining
 * edges of a chord without waiting in VBlank. */
static void sendNext(struct LowLevelBase *LowLevelBase)
{
    struct CreateKeys *keys = LowLevelBase->ll_Arch.llad_Keys;
    struct IOStdReq *io = LowLevelBase->ll_InputIO;
    struct Library *InputBase = LowLevelBase->ll_InputBase;
    UWORD port;

    if (keys->busy)
        return;

    for (port = 0; port < 2; port++)
    {
        UWORD changed = keys->sampled[port] ^ keys->sent[port];
        UWORD bit, code;

        BOOL repeat = !changed;
        if (repeat)
            changed = keys->repeat[port] & keys->sent[port];
        if (!changed)
            continue;
        for (bit = 0; !(changed & (1U << bit)); bit++)
            ;
        code = (port << 8) | codes[bit];
        if (repeat)
            keys->repeat[port] &= ~(1U << bit);
        else
        {
            keys->sent[port] ^= 1U << bit;
            if (!(keys->sent[port] & (1U << bit)))
                code |= IECODE_UP_PREFIX;
        }

        keys->event.ie_Class = IECLASS_RAWKEY;
        keys->event.ie_Code = code;
        keys->event.ie_SubClass = 0;
        keys->event.ie_Qualifier = PeekQualifier() & ~IEQUALIFIER_REPEAT;
        if (repeat)
            keys->event.ie_Qualifier |= IEQUALIFIER_REPEAT;
        io->io_Command = IND_WRITEEVENT;
        io->io_Data = &keys->event;
        io->io_Length = sizeof(keys->event);
        keys->busy = TRUE;
        SendIO((struct IORequest *)io);
        return;
    }
}

static AROS_INTH1(keyReply, struct LowLevelBase *, LowLevelBase)
{
    AROS_INTFUNC_INIT

    Disable();
    if (GetMsg(LowLevelBase->ll_InputMP))
    {
        LowLevelBase->ll_InputIO->io_Data = NULL;
        LowLevelBase->ll_Arch.llad_Keys->busy = FALSE;
        sendNext(LowLevelBase);
    }
    Enable();
    return FALSE;

    AROS_INTFUNC_EXIT
}

static AROS_INTH1(pollKeys, struct LowLevelBase *, LowLevelBase)
{
    AROS_INTFUNC_INIT

    struct CreateKeys *keys = LowLevelBase->ll_Arch.llad_Keys;
    UWORD port;

    for (port = 0; port < 2; port++)
    {
        if (keys->users[port])
        {
            ULONG state = ReadJoyPort(port);
            ULONG type = state & JP_TYPE_MASK;
            UWORD bit, down = keys->sampled[port];

            if (type == JP_TYPE_GAMECTLR || type == JP_TYPE_JOYSTK)
                down = (state & JP_DIRECTION_MASK) |
                    ((state & JP_BUTTON_MASK) >> (JPB_BUTTON_PLAY - 4));
            else if (type == JP_TYPE_MOUSE || type == JP_TYPE_NOTAVAIL)
                down = 0;

            keys->repeat[port] = 0;
            for (bit = 0; bit < CONTROL_COUNT; bit++)
            {
                UWORD mask = 1U << bit;
                if (!(down & mask))
                    continue;
                if (!(keys->sampled[port] & mask))
                    keys->held[port][bit] = REPEAT_DELAY;
                else if (keys->held[port][bit])
                    keys->held[port][bit]--;
                if (!keys->held[port][bit])
                    keys->repeat[port] |= mask;
            }
            keys->sampled[port] = down;
        }
    }
    sendNext(LowLevelBase);
    return FALSE;

    AROS_INTFUNC_EXIT
}

/* Called with task switching forbidden. Release keys held on the removed
 * ports, even if the application has already closed the library. */
static void removeKeys(struct LowLevelBase *LowLevelBase, BOOL all, ULONG port)
{
    struct CreateKeys *keys = LowLevelBase->ll_Arch.llad_Keys;
    struct MsgPort *mp = LowLevelBase->ll_InputMP;
    BOOL active = keys->users[0] || keys->users[1];

    if (all)
        keys->users[0] = keys->users[1] = 0;
    else if (--keys->users[port])
        return;

    if (active && !keys->users[0] && !keys->users[1])
        RemIntServer(INTB_VERTB, &keys->vblank);

    Disable();
    if (!keys->users[0])
        keys->sampled[0] = keys->repeat[0] = 0;
    if (!keys->users[1])
        keys->sampled[1] = keys->repeat[1] = 0;
    sendNext(LowLevelBase);
    Enable();

    /* An outstanding reply still references the event and soft interrupt.
     * Keep that one buffer for reuse or cleanup on the next close. */
    if (!keys->users[0] && !keys->users[1] && !keys->busy)
    {
        mp->mp_Flags = PA_IGNORE;
        mp->mp_SoftInt = NULL;
        LowLevelBase->ll_Arch.llad_Keys = NULL;
        FreeMem(keys, sizeof(*keys));
    }
}

BOOL llCreateKeys(struct LowLevelBase *LowLevelBase, ULONG port, BOOL add)
{
    struct CreateKeys *keys;
    BOOL success = FALSE;

    if (port > 1 || !LowLevelBase->ll_InputHandler)
        return FALSE;

    Forbid();
    keys = LowLevelBase->ll_Arch.llad_Keys;
    if (add)
    {
        if (!keys)
        {
            keys = AllocMem(sizeof(*keys), MEMF_PUBLIC | MEMF_CLEAR);
            if (!keys)
                goto done;
            keys->vblank.is_Node.ln_Type = NT_INTERRUPT;
            keys->vblank.is_Node.ln_Name = "lowlevel create keys";
            keys->vblank.is_Data = LowLevelBase;
            keys->vblank.is_Code = (VOID_FUNC)pollKeys;
            keys->reply.is_Node.ln_Type = NT_INTERRUPT;
            keys->reply.is_Data = LowLevelBase;
            keys->reply.is_Code = (VOID_FUNC)keyReply;
            LowLevelBase->ll_Arch.llad_Keys = keys;
            LowLevelBase->ll_InputMP->mp_SoftInt = &keys->reply;
            LowLevelBase->ll_InputMP->mp_Flags = PA_SOFTINT;
        }
        if (keys->users[port] == 0xffff)
            goto done;
        keys->users[port]++;
        if (keys->users[port] == 1 && !keys->users[port ^ 1])
            AddIntServer(INTB_VERTB, &keys->vblank);
        success = TRUE;
    }
    else if (keys && keys->users[port])
    {
        removeKeys(LowLevelBase, FALSE, port);
        success = TRUE;
    }
done:
    Permit();
    return success;
}

static int closeKeys(struct LowLevelBase *LowLevelBase)
{
    if (!LowLevelBase->ll_Lib.lib_OpenCnt && LowLevelBase->ll_Arch.llad_Keys)
        removeKeys(LowLevelBase, TRUE, 0);
    return TRUE;
}

ADD2CLOSELIB(closeKeys, 0)
