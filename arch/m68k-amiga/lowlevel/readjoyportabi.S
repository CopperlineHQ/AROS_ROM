/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include "aros/m68k/asm.h"

    .text
    .balign 4
    .globl AROS_SLIB_ENTRY(ReadJoyPort,LowLevel,5)

/* The Speris Legacy keeps its player pointer in A1 across the native
 * ReadJoyPort call. Preserve it even though C treats A1 as scratch. */
AROS_SLIB_ENTRY(ReadJoyPort,LowLevel,5):
    move.l %a1,%sp@-
    jsr AROS_SLIB_ENTRY(ReadJoyPortImpl,LowLevel,5)
    move.l %sp@+,%a1
    rts
