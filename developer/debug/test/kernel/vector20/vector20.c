/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    On a freshly booted CD32, check the initial state that Brian the Lion
    sees and exercise the real reserved vector with a format-zero frame.
*/
#include <aros/debug.h>
#include <exec/execbase.h>
#include <proto/exec.h>

extern ULONG enterVector(void);
extern void recordVector(void);

asm (
    "    .text\n"
    "    .balign 2\n"
    "    .globl enterVector\n"
    "enterVector:\n"
    "    move.w #0x50,%sp@-\n"       /* Format zero, vector 20 */
    "    pea 1f\n"
    "    move.w %sr,%sp@-\n"
    "    move.l 0x50:w,%sp@-\n"
    "    rts\n"
    "1:  rte\n"                     /* Return from Supervisor() */
    "    .globl recordVector\n"
    "recordVector:\n"
    "    move.l %sp@+,%d0\n"        /* Exec trap argument */
    "    rte\n"
);

int main(void)
{
    struct Task *self = FindTask(NULL);
    APTR old = self->tc_TrapCode;
    ULONG trap;
    UBYTE play;

    if (!(SysBase->AttnFlags & AFF_68010))
        return 0;

    Disable();
    play = *(volatile UBYTE *)0x52 & 1;
    self->tc_TrapCode = (APTR)recordVector;
    trap = Supervisor(enterVector);
    self->tc_TrapCode = old;
    Enable();

    bug("VECTOR20 TEST: play %lu, trap %lu\n", (ULONG)play, trap);
    return play || trap != 20 ? 20 : 0;
}
