/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#ifndef  GAMEPORT_INTERN_H
#define  GAMEPORT_INTERN_H

#include <exec/types.h>
#include <exec/devices.h>
#include <exec/semaphores.h>
#include <exec/interrupts.h>
#include <exec/devices.h>

#include <oop/oop.h>
#include <devices/gameport.h>

/* Keep the existing eight bytes per entry. Mouse button and relative
 * qualifiers all fit in the upper byte of ie_Qualifier. */
struct GPEvent
{
    WORD x, y;
    UWORD ticks;
    UBYTE code, qualifiers;
};

#define GP_EVENTS 100
#define GP_BUFFER_BYTES (sizeof(struct GPEvent) * GP_EVENTS)

#define  GP_NUNITS        	2 /* Number of units supported by gameport.device */

#define  GP_MAXUNIT 		1 /* Highest possible gameport unit */

struct GPPort
{
    struct GPEvent *events;
    UWORD writePos;
    UWORD ticks;
    UWORD users;
    UBYTE type;
    UBYTE buttons;
    WORD x, y;
    struct GamePortTrigger trigger;
};

struct GameportBase
{
    struct Device      		gp_device;
    struct Library    		*gp_MouseHiddBase;

    struct MinList          	gp_PendingQueue; 	/* IOrequests (GPD_READEVENT)
						    	   not done quick */
    struct SignalSemaphore gp_Lock;

    struct Interrupt  		gp_VBlank;        	/* Gameport VBlank server */

    struct GPPort gp_ports[GP_NUNITS];

    OOP_Object	   		*gp_Hidd;		/* Hidd object to use */
    
    OOP_AttrBase                HiddInputAB_;
    OOP_AttrBase                HiddMouseAB_;
};

#ifdef HiddInputAB
#undef HiddInputAB
#endif
#ifdef HiddMouseAB
#undef HiddMouseAB
#endif
#define HiddInputAB (GPBase->HiddInputAB_)
#define HiddMouseAB (GPBase->HiddMouseAB_)

typedef struct GPUnit
{
    UWORD gpu_readPos;
    UWORD gpu_unitNum;
} GPUnit;

#endif /* GAMEPORT_INTERN_H */
