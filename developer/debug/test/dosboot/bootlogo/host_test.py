#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Decode the native Amiga boot screen's logo on the host.

Runs the production decoder (arch/m68k-amiga/dosboot/bootlogo.c) over the
generated logo data and compares the picture it draws with the CRC that
mklogo.py recorded for the logo it rendered.
"""

import argparse
import json
import pathlib
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
source = (pathlib.Path(__file__).resolve().parents[5] /
          'arch/m68k-amiga/dosboot/bootlogo.c')

# The host has no AROS headers: supply the types the decoder uses.
types = r'''
#include <stdint.h>
typedef uint8_t UBYTE;
typedef int8_t BYTE;
typedef uint16_t UWORD;
typedef int16_t WORD;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int16_t BOOL;
typedef void *APTR;
'''

checks = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CANARY 0xa5

static UBYTE planes[BOOTLOGO_PLANES * BOOTLOGO_PLANESIZE + 16];
static UBYTE row[BOOTLOGO_WIDTH + 16];

static ULONG crc32(const UBYTE *data, ULONG len, ULONG crc)
{
    ULONG i, b;

    for (i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320UL & -(crc & 1));
    }
    return crc;
}

static UBYTE pixel(UWORD x, UWORD y)
{
    UBYTE class = 0, p;

    for (p = 0; p < BOOTLOGO_PLANES; p++)
        if (planes[p * BOOTLOGO_PLANESIZE + y * BOOTLOGO_BPR + (x >> 3)] & (0x80 >> (x & 7)))
            class |= 1 << p;
    return class;
}

static void picture(void)
{
    UBYTE line[BOOTLOGO_WIDTH];
    ULONG crc = 0xffffffffUL;
    UWORD x, y;

    memset(planes + BOOTLOGO_PLANES * BOOTLOGO_PLANESIZE, CANARY, 16);
    memset(row + BOOTLOGO_WIDTH, CANARY, 16);
    assert(bootlogo_Unpack(planes, row) == sizeof(bootlogo_map));

    for (y = 0; y < BOOTLOGO_HEIGHT; y++)
    {
        for (x = 0; x < BOOTLOGO_WIDTH; x++)
        {
            line[x] = pixel(x, y);
            assert(line[x] < BOOTLOGO_CLASSES);
        }
        /* The padding at the end of each row stays clear. */
        for (; x < BOOTLOGO_BPR * 8; x++)
            assert(pixel(x, y) == 0);
        crc = crc32(line, BOOTLOGO_WIDTH, crc);
    }
    assert((crc ^ 0xffffffffUL) == BOOTLOGO_CRC);

    /* The letters keep clear of the edges of the picture. */
    for (x = 0; x < BOOTLOGO_WIDTH; x++)
        assert(pixel(x, 0) == 0 && pixel(x, BOOTLOGO_HEIGHT - 1) == 0);
    for (y = 0; y < BOOTLOGO_HEIGHT; y++)
        assert(pixel(0, y) == 0 && pixel(BOOTLOGO_WIDTH - 1, y) == 0);

    for (x = 0; x < 16; x++)
    {
        assert(planes[BOOTLOGO_PLANES * BOOTLOGO_PLANESIZE + x] == CANARY);
        assert(row[BOOTLOGO_WIDTH + x] == CANARY);
    }
}

static void colours(void)
{
    const UBYTE *table = NULL;
    UBYTE pen[BOOTLOGO_COLOURPENS];
    UWORD rgb[BOOTLOGO_COLOURPENS];
    ULONG moves = 0;
    UWORD y, i, n;

    for (y = 0; y < BOOTLOGO_HEIGHT; y++)
    {
        n = bootlogo_RowColours(&table, pen, rgb);
        /* The first row sets every pen: they are the picture's below. */
        assert(y > 0 || n == BOOTLOGO_COLOURPENS);
        assert(n <= BOOTLOGO_COLOURPENS);
        for (i = 0; i < n; i++)
        {
            assert(pen[i] >= BOOTLOGO_FIRSTPEN);
            assert(pen[i] < BOOTLOGO_FIRSTPEN + BOOTLOGO_COLOURPENS);
            assert(i == 0 || pen[i] > pen[i - 1]);
            assert(rgb[i] <= 0xfff);
        }
        moves += n;
    }
    assert(moves == BOOTLOGO_MOVES);
    assert(table == bootlogo_colours + sizeof(bootlogo_colours));
}

static void clipping(void)
{
    /* Keep 128 + 128 + 32 pixels of the row above, then ask for a run of
       16 pixels of class 3 where only 12 are left in the row. */
    static const UBYTE ops[] = { 0xff, 0xff, 0x9f, 0x3f, 0x00 };
    UWORD x;

    assert(BOOTLOGO_WIDTH > 288 && BOOTLOGO_WIDTH < 304);
    memset(row, 1, BOOTLOGO_WIDTH);
    memset(row + BOOTLOGO_WIDTH, CANARY, 16);
    assert(bootlogo_DecodeRow(ops, row) == ops + 4);
    for (x = 0; x < BOOTLOGO_WIDTH; x++)
        assert(row[x] == (x >= 288 ? 3 : 1));
    for (x = 0; x < 16; x++)
        assert(row[BOOTLOGO_WIDTH + x] == CANARY);
}

int main(void)
{
    picture();
    colours();
    clipping();
    printf("Boot logo %ux%u, %u classes, %zu + %zu bytes: passed\n",
           BOOTLOGO_WIDTH, BOOTLOGO_HEIGHT, BOOTLOGO_CLASSES,
           sizeof(bootlogo_map), sizeof(bootlogo_colours));
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='aros-bootlogo-') as temporary:
    root = pathlib.Path(temporary)
    header = root / 'exec/types.h'
    header.parent.mkdir(parents=True)
    header.write_text(types)
    unit = root / 'bootlogo_test.c'
    unit.write_text('#include ' + json.dumps(str(source)) + '\n' + checks)
    binary = root / 'bootlogo_test'
    subprocess.run(shlex.split(args.cc) + [
        '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-I', str(root), str(unit), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
