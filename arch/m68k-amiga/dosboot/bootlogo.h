#ifndef BOOTLOGO_H
#define BOOTLOGO_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Copperline logo of the native boot screen
*/

#include <exec/types.h>

#include "bootlogo_data.h"

/* The colour classes fit in three bitplanes, stored one after another. */
#define BOOTLOGO_PLANES     3
#define BOOTLOGO_BPR        (((BOOTLOGO_WIDTH + 15) >> 4) << 1)
#define BOOTLOGO_PLANESIZE  (BOOTLOGO_BPR * BOOTLOGO_HEIGHT)

/*
 * Decode one row of colour classes into row[], which holds the row above
 * on entry (zeroes for the first row). Returns the next row's opcodes.
 */
const UBYTE *bootlogo_DecodeRow(const UBYTE *ops, UBYTE *row);

/*
 * Draw the logo into BOOTLOGO_PLANES zeroed bitplanes. row is scratch
 * space for BOOTLOGO_WIDTH zeroed bytes. Returns the opcode bytes used.
 */
ULONG bootlogo_Unpack(UBYTE *planes, UBYTE *row);

/*
 * The colours of the logo change from row to row. Reads the changes of
 * the next row, storing pen numbers in pen[] and 12-bit RGB values in
 * rgb[] (BOOTLOGO_COLOURPENS entries each), and returns how many there
 * are. *table tracks the position: set it to NULL before the first row.
 */
UWORD bootlogo_RowColours(const UBYTE **table, UBYTE *pen, UWORD *rgb);

#endif /* BOOTLOGO_H */
