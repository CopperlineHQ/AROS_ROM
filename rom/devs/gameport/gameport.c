/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Gameport device
*/

#define DEBUG 0
#include <aros/debug.h>

/****************************************************************************************/

#include <exec/interrupts.h>
#include <exec/initializers.h>
#include <hardware/intbits.h>
#include <devices/inputevent.h>
#include <devices/gameport.h>
#include <devices/newstyle.h>
#include <devices/rawkeycodes.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/oop.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <exec/lists.h>
#include <oop/oop.h>
#include <utility/utility.h>
#include <hidd/input.h>
#include <hidd/mouse.h>
#include <aros/libcall.h>
#include <aros/asmcall.h>
#include <aros/symbolsets.h>
#include "gameport_intern.h"

#ifdef  __GNUC__
#include "gameport_gcc.h"
#endif

#include LC_LIBDEFS_FILE
#include <input_platform.h>
#include <gameport_platform.h>

#define DCB(x)

/****************************************************************************************/

#define NEWSTYLE_DEVICE 1
#define ALIGN_IS_EVIL   1

#define ioStd(x)        ((struct IOStdReq *)x)
#define gpUn            ((struct GPUnit *)(ioreq->io_Unit))

#define min(a,b)        ((a) < (b)) ? (a) : (b)
#define ABS(a)          (((a) >= 0) ? (a) : (-(a)))
#define ALIGN(x)        ((((x) + (__AROS_STRUCTURE_ALIGNMENT - 1)) / \
                        __AROS_STRUCTURE_ALIGNMENT) * __AROS_STRUCTURE_ALIGNMENT)

#if ALIGN_IS_EVIL

#define NUM_INPUTEVENTS(bytesize) ((bytesize) / sizeof(struct InputEvent))
#define NEXT_INPUTEVENT(event)    (((struct InputEvent *)(event)) + 1)

#else

/* Number of InputEvents we can store in io_Data */
/* be careful, the io_Length might be the size of the InputEvent structure,
   but it can be that the ALIGN() returns a larger size and then nEvents would
   be 0.
 */

#define NUM_INPUTEVENTS(bytesize) (((bytesize) == sizeof(struct InputEvent)) ? \
                                   1 : (bytesize) / ALIGN(sizeof(struct InputEvent)))
#define NEXT_INPUTEVENT(event)    ((struct InputEvent *)((UBYTE*)(event) + \
                                   ALIGN(sizeof(struct InputEvent))))

#endif /* ALIGN_IS_EVIL */

#define IECODE_DUMMY_WHEEL 0xFE

/****************************************************************************************/

#if NEWSTYLE_DEVICE

static const UWORD SupportedCommands[] =
{
    CMD_CLEAR,
    GPD_ASKCTYPE,
    GPD_SETCTYPE,
    GPD_ASKTRIGGER,
    GPD_SETTRIGGER,
    GPD_READEVENT,
    NSCMD_DEVICEQUERY,
    0
};

#endif

/****************************************************************************************/

static void fillrequest(struct IORequest *ioreq, struct GPPort *port);
static VOID mouseCallback(struct GameportBase *GPBase,
                          struct pHidd_Mouse_ExtEvent *ev);


/****************************************************************************************/

/* Called with interrupts disabled. Each port has its own producer and
 * each open request has its own cursor in that port's event stream. */
static void queueEvent(struct GameportBase *GPBase, struct GPPort *port,
                       UWORD code, WORD x, WORD y, UWORD flags)
{
    struct IORequest *ioreq, *next;
    struct GPEvent *event = &port->events[port->writePos++];
    UWORD qualifiers = (flags & vHidd_Mouse_Relative) ? IEQUALIFIER_RELATIVEMOUSE : 0;

    if (port->buttons & 1)
        qualifiers |= IEQUALIFIER_LEFTBUTTON;
    if (port->buttons & 2)
        qualifiers |= IEQUALIFIER_RBUTTON;
    if (port->buttons & 4)
        qualifiers |= IEQUALIFIER_MIDBUTTON;
    event->qualifiers = qualifiers >> 8;
    event->code = code;
    event->x = x;
    event->y = y;
    event->ticks = port->ticks;
    port->ticks = 0;
    if (port->writePos == GP_EVENTS)
        port->writePos = 0;

    ForeachNodeSafe((struct List *)&GPBase->gp_PendingQueue, ioreq, next)
    {
        if (&GPBase->gp_ports[gpUn->gpu_unitNum] != port ||
            gpUn->gpu_readPos == port->writePos)
            continue;
        fillrequest(ioreq, port);
        Remove((struct Node *)ioreq);
        ReplyMsg((struct Message *)ioreq);
    }
}

static void pollRelative(struct GameportBase *GPBase, ULONG unit)
{
    struct GPPort *port = &GPBase->gp_ports[unit];
    const struct GamePortTrigger *trigger = &port->trigger;
    WORD x, y;
    UBYTE buttons, changed;
    BOOL motion;

    if (!ReadPlatformJoystick(unit, &x, &y, &buttons))
        return;

    port->x += x;
    port->y += y;
    changed = port->buttons ^ buttons;
    port->buttons = buttons;
    motion = (port->x && ABS(port->x) >= trigger->gpt_XDelta) ||
             (port->y && ABS(port->y) >= trigger->gpt_YDelta) ||
             (trigger->gpt_Timeout && port->ticks >= trigger->gpt_Timeout);

    /* A button transition can carry the accumulated movement too. */
    for (UWORD bit = 1; bit <= 2; bit <<= 1)
    {
        UWORD code = bit == 1 ? IECODE_LBUTTON : IECODE_RBUTTON;
        BOOL down = (buttons & bit) != 0;
        if (!(changed & bit) ||
            !(trigger->gpt_Keys & (down ? GPTF_DOWNKEYS : GPTF_UPKEYS)))
            continue;
        if (!down)
            code |= IECODE_UP_PREFIX;
        queueEvent(GPBase, port, code, port->x, port->y, vHidd_Mouse_Relative);
        port->x = port->y = 0;
        motion = FALSE;
    }
    if (motion)
    {
        queueEvent(GPBase, port, IECODE_NOBUTTON, port->x, port->y, vHidd_Mouse_Relative);
        port->x = port->y = 0;
    }
}

AROS_INTH1(gpVBlank, LIBBASETYPEPTR, GPBase)
{
    AROS_INTFUNC_INIT

    for (ULONG unit = 0; unit < GP_NUNITS; ++unit)
    {
        struct GPPort *port = &GPBase->gp_ports[unit];
        if (port->ticks < 0xffff)
            port->ticks++;
        if (port->type == GPCT_RELJOYSTICK)
        {
            Disable();
            pollRelative(GPBase, unit);
            Enable();
        }
    }

    return 0;

    AROS_INTFUNC_EXIT
}

static int GM_UNIQUENAME(init)(LIBBASETYPEPTR GPBase)
{
    HiddInputAB = 0;
    HiddMouseAB = 0;

    InitSemaphore(&GPBase->gp_Lock);
    NEWLIST(&GPBase->gp_PendingQueue);

    GPBase->gp_VBlank.is_Code         = (VOID_FUNC)gpVBlank;
    GPBase->gp_VBlank.is_Data         = GPBase;
    GPBase->gp_VBlank.is_Node.ln_Name = "Gameport VBlank server";
    GPBase->gp_VBlank.is_Node.ln_Pri  = 0;
    GPBase->gp_VBlank.is_Node.ln_Type = NT_INTERRUPT;
        
    /* Add a VBLANK server to take care of event timing. */
    AddIntServer(INTB_VERTB, &GPBase->gp_VBlank);
    
    return TRUE;
}

/****************************************************************************************/

static void NativeMouseEvent(APTR context, APTR event)
{
    mouseCallback(context, event);
}

static BOOL OpenMouseHidd(struct GameportBase *GPBase)
{
    struct Library *OOPBase;
    BOOL ready = FALSE;

    if (GPBase->gp_MouseHiddBase)
        return TRUE;

    OOPBase = OpenLibrary("oop.library", 0);
    if (!OOPBase)
        return FALSE;

    HiddInputAB = OOP_ObtainAttrBase(IID_Hidd_Input);
    if (HiddInputAB)
    {
        if (!HiddMouseAB)
            HiddMouseAB = OOP_ObtainAttrBase(IID_Hidd_Mouse);
        if (HiddMouseAB)
        {
            GPBase->gp_MouseHiddBase = OpenLibrary("mouse.hidd", 0);
            if (GPBase->gp_MouseHiddBase)
            {
                struct TagItem tags[] = {
                    { aHidd_Input_IrqHandler, (IPTR)mouseCallback },
                    { aHidd_Input_IrqHandlerData, (IPTR)GPBase },
                    { TAG_DONE, 0 }
                };
                GPBase->gp_Hidd = OOP_NewObject(NULL, CLID_Hidd_Mouse, tags);
                ready = GPBase->gp_Hidd != NULL;
                if (!ready)
                {
                    CloseLibrary(GPBase->gp_MouseHiddBase);
                    GPBase->gp_MouseHiddBase = NULL;
                }
            }
        }
        OOP_ReleaseAttrBase(IID_Hidd_Input);
    }
    CloseLibrary(OOPBase);
    return ready;
}

static int GM_UNIQUENAME(open)
(
    LIBBASETYPEPTR GPBase,
    struct IORequest *ioreq,
    ULONG unitnum,
    ULONG flags
)
{
    enum InputBackendResult backend;

    /* Erroneous unit? */
    if (unitnum > GP_MAXUNIT)
    {
        ioreq->io_Error = IOERR_OPENFAIL;

        return FALSE;
    }
   
    if (ioreq->io_Message.mn_Length < sizeof(struct IOStdReq))
    {
        D(bug("[GamePort] %s: IORequest structure passed to OpenDevice "
              "is too small!\n", __func__));
        ioreq->io_Error = IOERR_OPENFAIL;

        return FALSE;
    }
    
    struct GPPort *port = &GPBase->gp_ports[unitnum];
    ioreq->io_Unit = AllocMem(sizeof(GPUnit), MEMF_CLEAR);
    if (!ioreq->io_Unit)
        goto fail;

    if (!port->events)
        port->events = AllocMem(GP_BUFFER_BYTES, MEMF_ANY);
    if (!port->events)
        goto fail;

    if (unitnum == 0)
    {
        backend = OpenPlatformInput(TRUE, NativeMouseEvent, GPBase, SysBase);
        if (backend == INPUT_BACKEND_FAILED ||
            (backend == INPUT_BACKEND_HIDD && !OpenMouseHidd(GPBase)))
            goto fail;
    }
    port->users++;
    gpUn->gpu_unitNum = unitnum;
    gpUn->gpu_readPos = port->writePos;
    return TRUE;

fail:
    if (ioreq->io_Unit)
        FreeMem(ioreq->io_Unit, sizeof(GPUnit));
    ioreq->io_Unit = NULL;
    ioreq->io_Error = IOERR_OPENFAIL;
    return FALSE;
}

/****************************************************************************************/

static int GM_UNIQUENAME(close)
(
    LIBBASETYPEPTR GPBase,
    struct IORequest *ioreq
)
{
    struct GPPort *port = &GPBase->gp_ports[gpUn->gpu_unitNum];

    /* The mouse callback stays installed for the life of the device. */
    if (!--port->users && gpUn->gpu_unitNum != 0)
    {
        port->type = GPCT_NOCONTROLLER;
        FreeMem(port->events, GP_BUFFER_BYTES);
        *port = (struct GPPort){0};
    }
    FreeMem(ioreq->io_Unit, sizeof(GPUnit));

    return TRUE;
}

/****************************************************************************************/

ADD2INITLIB(GM_UNIQUENAME(init),0)
ADD2OPENDEV(GM_UNIQUENAME(open),0)
ADD2CLOSEDEV(GM_UNIQUENAME(close),0)

/****************************************************************************************/

AROS_LH1(void, beginio,
 AROS_LHA(struct IORequest *, ioreq, A1),
           struct GameportBase *, GPBase, 5, Gameport)
{
    AROS_LIBFUNC_INIT

    struct GPPort *port = &GPBase->gp_ports[gpUn->gpu_unitNum];
    BOOL request_queued = FALSE;
    
    D(bug("[GamePort] %s(ioreq=%p, cmd=%d)\n", __func__, ioreq, ioreq->io_Command));

    /* WaitIO will look into this */
    ioreq->io_Message.mn_Node.ln_Type = NT_MESSAGE;
    ioreq->io_Error = 0;
    
    switch (ioreq->io_Command)
    {
#if NEWSTYLE_DEVICE
    case NSCMD_DEVICEQUERY:
        if(ioStd(ioreq)->io_Length < ((LONG)OFFSET(NSDeviceQueryResult, SupportedCommands)) + sizeof(UWORD *))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
        }
        else
        {
            struct NSDeviceQueryResult *d;
            
            d = (struct NSDeviceQueryResult *)ioStd(ioreq)->io_Data;
            
            d->DevQueryFormat    = 0;
            d->SizeAvailable     = sizeof(struct NSDeviceQueryResult);
            d->DeviceType        = NSDEVTYPE_GAMEPORT;
            d->DeviceSubType     = 0;
            d->SupportedCommands = (UWORD *)SupportedCommands;
            
            ioStd(ioreq)->io_Actual   = sizeof(struct NSDeviceQueryResult);
        }
        break;
#endif
        
    case CMD_CLEAR:
        Disable();
        gpUn->gpu_readPos = port->writePos;
        port->x = port->y = 0;
        port->ticks = 0;
        Enable();
        break;
        
    case GPD_ASKCTYPE:
        if (ioStd(ioreq)->io_Length < sizeof(UBYTE))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
            break;
        }
        
        ObtainSemaphoreShared(&GPBase->gp_Lock);
        *((UBYTE *)(ioStd(ioreq)->io_Data)) = port->type;
        ReleaseSemaphore(&GPBase->gp_Lock);
        break;
        
    case GPD_SETCTYPE:
        if (ioStd(ioreq)->io_Length != sizeof(UBYTE))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
            break;
        }
        
        ObtainSemaphore(&GPBase->gp_Lock);
        Disable();
        port->type = *((UBYTE *)(ioStd(ioreq)->io_Data));
        port->x = port->y = port->buttons = 0;
        port->ticks = 0;
        gpUn->gpu_readPos = port->writePos;
        Enable();
        ReleaseSemaphore(&GPBase->gp_Lock);
        break;
        
    case GPD_ASKTRIGGER:
        if (ioStd(ioreq)->io_Length != sizeof(struct GamePortTrigger))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
            break;
        }
        
        Disable();
        *((struct GamePortTrigger *)(ioStd(ioreq)->io_Data)) = port->trigger;
        Enable();
        break;
        
    case GPD_SETTRIGGER:
        if (ioStd(ioreq)->io_Length != sizeof(struct GamePortTrigger))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
            break;
        }
        
        Disable();
        port->trigger = *((struct GamePortTrigger *)(ioStd(ioreq)->io_Data));
        Enable();
        break;
        
    case GPD_READEVENT:
        ioStd(ioreq)->io_Actual = 0;
        if (ioStd(ioreq)->io_Length < sizeof(struct InputEvent))
        {
            ioreq->io_Error = IOERR_BADLENGTH;
            break;
        }
        Disable();
        if (gpUn->gpu_readPos != port->writePos)
            fillrequest(ioreq, port);
        else
        {
            request_queued = TRUE;
            ioreq->io_Flags &= ~IOF_QUICK;
            AddTail((struct List *)&GPBase->gp_PendingQueue, (struct Node *)ioreq);
        }
        Enable();
        break;

    default:
        ioreq->io_Error = IOERR_NOCMD;
        break;
        
    } /* switch (ioreq->io_Command) */
    
    /* If the quick bit is not set, send the message to the port */
    if (!(ioreq->io_Flags & IOF_QUICK) && !request_queued)
    {
        ReplyMsg(&ioreq->io_Message);
    }
    
    AROS_LIBFUNC_EXIT
}

/******************************************************************************/


AROS_LH1(LONG, abortio,
 AROS_LHA(struct IORequest *,    ioreq,  A1),
          struct GameportBase *, GPBase, 6,  Gameport)
{
    AROS_LIBFUNC_INIT

    LONG ret = -1;
    struct IORequest *pending;

    Disable();
    ForeachNode((struct List *)&GPBase->gp_PendingQueue, pending)
    {
        if (pending == ioreq)
        {
            Remove((struct Node *)ioreq);
            ioreq->io_Error = IOERR_ABORTED;
            ReplyMsg(&ioreq->io_Message);
            ret = 0;
            break;
        }
    }

    Enable();
    
    return ret;
    
    AROS_LIBFUNC_EXIT
}

/****************************************************************************************/

static VOID mouseCallback(struct GameportBase *GPBase,
                          struct pHidd_Mouse_ExtEvent *ev)
{
    struct GPPort *port = &GPBase->gp_ports[0];
    UWORD amigacode = 0;
    UBYTE button = 0;
    
    DCB(bug("[GamePort] %s(GPBase=%p, button=%d, x=%d, y=%d, type=%d, flags=0x%04X)\n",
          __func__,
          GPBase, ev->button, ev->x, ev->y, ev->type, ev->flags);)
    
    /* Convert the event */
    switch (ev->button)
    {
        case vHidd_Mouse_Button1:
            amigacode = IECODE_LBUTTON;
            button = 1;
            break;

        case vHidd_Mouse_Button2:
            amigacode = IECODE_RBUTTON;
            button = 2;
            break;

        case vHidd_Mouse_Button3:
            amigacode = IECODE_MBUTTON;
            button = 4;
            break;
    }
    
    switch (ev->type)
    {
        case vHidd_Mouse_Release:
            amigacode |= IECODE_UP_PREFIX;
            break;

        case vHidd_Mouse_Motion:
            amigacode = IECODE_NOBUTTON;
            break;
            
        case vHidd_Mouse_WheelMotion:
            amigacode = IECODE_DUMMY_WHEEL;
            break;
    }

    DCB(bug("[GamePort] %s: pushing event %d @ %d,%d to event-buffer\n", __func__, amigacode, ev->x, ev->y));

    Disable();

    if (ev->type == vHidd_Mouse_Press)
        port->buttons |= button;
    else if (ev->type == vHidd_Mouse_Release)
        port->buttons &= ~button;
    queueEvent(GPBase, port, amigacode, ev->x, ev->y, ev->flags);
    Enable();
}

/****************************************************************************************/

/* The caller holds off interrupts and has at least one event to read. */
static void fillrequest(struct IORequest *ioreq, struct GPPort *port)
{
    struct InputEvent *event = ioStd(ioreq)->io_Data;
    ULONG capacity = NUM_INPUTEVENTS(ioStd(ioreq)->io_Length);
    ULONG count = 0;

    do
    {
        const struct GPEvent *source = &port->events[gpUn->gpu_readPos++];
        if (gpUn->gpu_readPos == GP_EVENTS)
            gpUn->gpu_readPos = 0;

        event->ie_Class = IECLASS_RAWMOUSE;
        event->ie_SubClass = gpUn->gpu_unitNum;
        event->ie_Code = source->code;
        event->ie_Qualifier = (UWORD)source->qualifiers << 8;
        event->ie_X = source->x;
        event->ie_Y = source->y;
        event->ie_TimeStamp.tv_secs = source->ticks;
        event->ie_TimeStamp.tv_micro = 0;
        if (source->code == IECODE_DUMMY_WHEEL && (source->x || source->y))
        {
            event->ie_Class = IECLASS_NEWMOUSE;
            if (source->y)
                event->ie_Code = source->y < 0 ? RAWKEY_NM_WHEEL_UP : RAWKEY_NM_WHEEL_DOWN;
            else
                event->ie_Code = source->x < 0 ? RAWKEY_NM_WHEEL_LEFT : RAWKEY_NM_WHEEL_RIGHT;
            event->ie_X = event->ie_Y = 0;
        }
        if (++count == capacity || gpUn->gpu_readPos == port->writePos)
            break;
        event->ie_NextEvent = NEXT_INPUTEVENT(event);
        event = event->ie_NextEvent;
    } while (TRUE);

    event->ie_NextEvent = NULL;
    ioStd(ioreq)->io_Actual = count * sizeof(*event);
}
