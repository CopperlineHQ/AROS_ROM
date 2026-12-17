/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include "aros/m68k/asm.h"

    .text
    .balign 4
    .globl AmigaOwnBlitter
    .globl AmigaDisownBlitter

/* Classic Amiga callers keep blitter dimensions and pointers in these
 * registers across the ownership calls. Keep the shared implementation. */
AmigaOwnBlitter:
    movem.l %d0-%d2/%a0-%a1,%sp@-
    move.w 0xdff01c,%d2
    jsr AROS_SLIB_ENTRY(OwnBlitter,Graphics,76)
    bra.s .Lrestore

AmigaDisownBlitter:
    movem.l %d0-%d2/%a0-%a1,%sp@-
    move.w 0xdff01c,%d2
    jsr AROS_SLIB_ENTRY(DisownBlitter,Graphics,77)

.Lrestore:
    /* A caller can enable its own interrupts inside Disable(). The nested
     * Enable() in the shared code then leaves INTEN clear. Restore only
     * the master bit if it was set on entry, leaving all sources alone. */
    btst #14,%d2
    beq.s .Ldone
    btst #6,0xdff01c
    bne.s .Ldone
    move.w #0xc000,0xdff09a
.Ldone:
    movem.l %sp@+,%d0-%d2/%a0-%a1
    rts
