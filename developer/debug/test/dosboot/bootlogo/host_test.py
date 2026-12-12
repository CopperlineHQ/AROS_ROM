#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Check the native Amiga boot screen on the host.

Runs the production decoder (arch/m68k-amiga/dosboot/bootlogo.c) over the
generated data. Check the hires pixels after Copper colour changes and
follow the spark and stars through the sprite DMA stream.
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

static UBYTE planes[SCREEN_DEPTH * SCENE_PLANESIZE + 16];
static UBYTE row[BOOTLOGO_SCRATCH + 16];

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

    for (p = 0; p < SCREEN_DEPTH; p++)
        if (planes[p * SCENE_PLANESIZE + y * SCENE_BPR + (x >> 3)] & (0x80 >> (x & 7)))
            class |= 1 << p;
    return class;
}

static void picture(void)
{
    UBYTE line[BOOTLOGO_WIDTH];
    ULONG crc = 0xffffffffUL;
    UWORD x, y;

    /* A full-width non-interlaced hires logo must contain detail between
     * pairs of pixels that would be identical in a doubled lores bitmap. */
    UWORD detail = 0;
    assert(SCREEN_WIDTH == 640 && BOOTLOGO_WIDTH == 600 && BOOTLOGO_HEIGHT == 53);
    memset(planes + SCREEN_DEPTH * SCENE_PLANESIZE, CANARY, 16);
    memset(row + BOOTLOGO_SCRATCH, CANARY, 16);
    assert(bootlogo_Unpack(planes, row) == sizeof(bootlogo_map));

    for (y = 0; y < BOOTLOGO_HEIGHT; y++)
    {
        for (x = 0; x < BOOTLOGO_WIDTH; x++)
        {
            line[x] = pixel(LOGO_X + x, y);
            assert(line[x] < BOOTLOGO_CLASSES);
            if ((x & 1) && line[x] != line[x - 1])
                detail++;
        }
        /* Both margins stay clear. */
        for (x = 0; x < LOGO_X; x++)
            assert(!pixel(x, y) && !pixel(SCREEN_WIDTH - 1 - x, y));
        crc = crc32(line, BOOTLOGO_WIDTH, crc);
    }
    assert((crc ^ 0xffffffffUL) == BOOTLOGO_CRC);
    assert(detail > 100);

    /* The letters keep clear of the edges of the picture. */
    for (x = 0; x < BOOTLOGO_WIDTH; x++)
        assert(!pixel(LOGO_X + x, 0) && !pixel(LOGO_X + x, BOOTLOGO_HEIGHT - 1));
    for (y = 0; y < BOOTLOGO_HEIGHT; y++)
        assert(!pixel(LOGO_X, y) && !pixel(LOGO_X + BOOTLOGO_WIDTH - 1, y));

    for (x = 0; x < 16; x++)
    {
        assert(planes[SCREEN_DEPTH * SCENE_PLANESIZE + x] == CANARY);
        assert(row[BOOTLOGO_SCRATCH + x] == CANARY);
    }
}

/* The skyline must meet the grid, with stars clear of the reflections.
 * Check the grid recedes towards the centre on both sides. */
static void landscape(void)
{
    UWORD x, y, stars = 0, towers = 0, bars = 0, gap = 0, last = HORIZON;

    for (x = 0; x < SCREEN_WIDTH; x++)
    {
        UBYTE base = pixel(x, HORIZON - 1 - LOGO_Y);
        UBYTE roof = pixel(x, HORIZON - 10 - LOGO_Y);

        assert(base == PEN_BACK || base == PEN_WHITE);
        towers += roof == PEN_BACK || roof == PEN_WHITE;
        if (x >= X_SCALE * LINE_X && x < X_SCALE * (LINE_X + LINE_WIDTH))
            assert(pixel(x, LINE_Y - LOGO_Y) == PEN_COPPER);
    }
    for (y = LINE_Y + 1; y < HORIZON; y++)
        for (x = 0; x < SCREEN_WIDTH; x++)
            stars += pixel(x, y - LOGO_Y) == PEN_LIGHT;
    assert(stars > 30);
    assert(towers > 0 && towers < SCREEN_WIDTH);

    for (y = HORIZON; y <= GRID_END; y++)
    {
        UWORD lit = 0;

        for (x = 0; x < SCREEN_WIDTH; x++)
        {
            UBYTE pen = pixel(x, y - LOGO_Y);
            assert(pen == PEN_BACK || pen == PEN_SKY);
            assert(pen == pixel(SCREEN_WIDTH - 1 - x, y - LOGO_Y));
            lit += pen != PEN_BACK;
        }
        assert(lit >= 6);
        if (lit == SCREEN_WIDTH)
        {
            assert(!bars || y - last > gap);
            gap = y - last;
            last = y;
            bars++;
        }
    }
    assert(bars >= 5);
}

static void screen(void)
{
    UWORD pens[32] = { 0 };
    UWORD x, y, i = 0;
    ULONG crc = 0xffffffffUL;
    UWORD count = sizeof(colours) / sizeof(colours[0]);
    UWORD silver = 0, reflections = 0;

    assert(sizeof(palette) / sizeof(palette[0]) == (1 << SCREEN_DEPTH));
    memcpy(pens, palette, sizeof(palette));
    assert(DISK_Y + BOOTDISK_HEIGHT <= TITLE_Y);
    assert(CREDIT_Y + 8 <= LAYOUT_HEIGHT);

    /* Replay the list in beam order within the 200-line layout. */
    for (y = LOGO_Y; y < LAYOUT_HEIGHT; y++)
    {
        if (i < count && colours[i] == ROW(y))
        {
            i++;
            assert(i < count && colours[i] < 0xf000);
            while (i < count && colours[i] < 0xf000)
            {
                UWORD word = colours[i++];
                assert((word >> 12) < sizeof(registers) / sizeof(registers[0]));
                assert(registers[word >> 12] < 32);
                pens[registers[word >> 12]] = word & 0xfff;
            }
        }
        if (y < LOGO_Y + BOOTLOGO_HEIGHT)
        {
            for (x = 0; x < BOOTLOGO_WIDTH; x++)
            {
                /* Only the chrome pens vary across the logo. */
                UBYTE pen = pixel(LOGO_X + x, y - LOGO_Y);
                UWORD rgb = pen ? pens[pen] : 0;
                UBYTE bytes[2] = { rgb >> 8, rgb & 255 };

                crc = crc32(bytes, 2, crc);
            }
        }
        if (y >= DRIVE_Y && y < DRIVE_Y + 18)
        {
            for (x = PEN_WHITE; x <= PEN_SHADE; x++)
                assert(pens[x] == palette[x]);
        }
        if (y >= DRIVE_Y && y < DISK_Y + BOOTDISK_HEIGHT)
        {
            /* Both pairs of sprites must match through every reflection. */
            assert(pens[25] == pens[29] && pens[26] == pens[30] && pens[27] == pens[31]);
            assert(pens[25] != pens[26] && pens[26] != pens[27]);
            if (y >= DISK_Y && silver != pens[27])
            {
                silver = pens[27];
                reflections++;
            }
        }
        if (y == LINE_Y)
            assert(pens[21] && pens[22] && pens[23] == 0xfff);
        if (y >= STAR_Y && y < STAR_Y + 2 * STAR_COUNT)
            assert(pens[22] && pens[22] < pens[23] && pens[23] == 0xfff);
        if (y == HORIZON - 1)
            assert(pens[PEN_SKY] == 0xfb8);
        if (y == HORIZON)
            assert(pens[PEN_SKY] == 0xfea);
        if (y == GRID_END)
            assert(pens[PEN_SKY] == 0x112);
    }
    assert(i == count && reflections >= 3);
    /* RGB4 pixels from the hires artwork generator, in big endian order. */
    assert((crc ^ 0xffffffffUL) == 0x90bcd177UL);
}

/* Follow channel 2 from the spark to the terminating pair. Read positions
 * from the two DMA words, including the half-clock horizontal bit. */
static void starfield(void)
{
    enum { LEFT = 129, TOP = 72, FRAMES = 1280 };
    const UWORD sx = LEFT + LINE_X - SPARK_HOTX;
    const UWORD sy = TOP + LINE_Y - SPARK_HOTY;
    UWORD chip[2 + 2 * SPARK_HEIGHT + STAR_WORDS + 3] = { 0 };
    UWORD *first = chip + 2 + 2 * SPARK_HEIGHT;
    UWORD last[STAR_COUNT], travelled[STAR_COUNT] = { 0 };
    UWORD brightness[STAR_COUNT] = { 0 };
    UWORD i, frame, fast = 0, slow = 0;
    struct BootStars stars;

    chip[0] = (sy << 8) | (sx >> 1);
    chip[1] = ((sy + SPARK_HEIGHT) << 8) | (sx & 1);
    first[STAR_WORDS + 2] = CANARY;
    bootstars_Init(&stars, chip);
    for (frame = 0; frame <= FRAMES; frame++)
    {
        UWORD *dma = first;
        UWORD stop = sy + SPARK_HEIGHT;
        UWORD visible = 0, left = 0, right = 0;

        bootstars_Animate(&stars, chip);
        assert((chip[0] >> 8) == sy && (chip[1] >> 8) == stop);
        assert(2 * (chip[0] & 255) + (chip[1] & 1) == sx + frame % LINE_WIDTH);
        for (i = 0; i < STAR_COUNT; i++, dma += 4)
        {
            UWORD y = dma[0] >> 8;
            UWORD x = 2 * (dma[0] & 255) + (dma[1] & 1) - LEFT;
            UWORD colour = (dma[2] >> 15) | ((dma[3] >> 15) << 1);

            assert(!(dma[1] & 0xfe));
            assert(y > stop && y < TOP + HORIZON);
            stop = dma[1] >> 8;
            assert(stop == y + 1 && x < LORES_WIDTH);
            assert(!((dma[2] | dma[3]) & 0x7fff));
            if (colour)
            {
                assert(colour == 2 || colour == 3);
                assert(!brightness[i] || brightness[i] == colour);
                brightness[i] = colour;
                assert(x < DRIVE_X || x >= LORES_WIDTH - DRIVE_X);
                left += x < DRIVE_X;
                right += x >= LORES_WIDTH - DRIVE_X;
                visible++;
            }
            if (frame)
            {
                UWORD step = (last[i] + LORES_WIDTH - x) % LORES_WIDTH;
                assert(step <= 1);
                travelled[i] += step;
            }
            last[i] = x;
        }
        assert(visible >= 6 && left && right);
        assert(!dma[0] && !dma[1] && dma[2] == CANARY);
    }
    for (i = 0; i < STAR_COUNT; i++)
    {
        fast += brightness[i] == 3 && travelled[i] == FRAMES;
        slow += brightness[i] == 2 && travelled[i] == FRAMES / 2;
    }
    assert(fast && slow && fast + slow == STAR_COUNT);
}

static void clipping(void)
{
    /* Copy 588 pixels from above, then ask for a run of 16 with 12 left. */
    static const UBYTE ops[] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xab, 0x3f };
    UBYTE *line = row + 2, *prev = line + BOOTLOGO_STRIDE;
    UWORD x;

    memset(row, CANARY, BOOTLOGO_SCRATCH);
    memset(prev, 1, BOOTLOGO_WIDTH);
    assert(DecodeRow(ops, line, prev) == ops + sizeof(ops));
    for (x = 0; x < BOOTLOGO_WIDTH; x++)
        assert(line[x] == (x >= 588 ? 3 : 1));
    assert(line[-1] == CANARY && line[BOOTLOGO_WIDTH] == CANARY);
}

int main(void)
{
    picture();
    landscape();
    screen();
    starfield();
    clipping();
    printf("Boot logo %ux%u, %u stars, %zu shape + %zu scene colour bytes: passed\n",
           BOOTLOGO_WIDTH, BOOTLOGO_HEIGHT, STAR_COUNT,
           sizeof(bootlogo_map), sizeof(colours));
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
