#ifndef BOOTLOGO_H
#define BOOTLOGO_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Copperline logo of the native boot screen
*/

#include <exec/types.h>

#include "bootlogo_data.h"

/* Two rows of colour classes, each with two guard pixels on either side. */
#define BOOTLOGO_STRIDE     (BOOTLOGO_WIDTH + 4)
#define BOOTLOGO_SCRATCH    (2 * BOOTLOGO_STRIDE)

/* Draw the logo and landscape into SCREEN_DEPTH zeroed planes of
 * SCENE_PLANESIZE bytes each, using BOOTLOGO_SCRATCH zeroed bytes.
 * Return the number of bytes consumed from bootlogo_map. */
ULONG bootlogo_Unpack(UBYTE *planes, UBYTE *scratch);

#endif /* BOOTLOGO_H */
