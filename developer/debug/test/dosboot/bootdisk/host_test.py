#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Play the native Amiga boot screen's disk animation on the host.

Runs the production code (arch/m68k-amiga/dosboot/bootdisk.c) frame by
frame and follows its sprite DMA streams the way the display does: the
control words give the lines to show, and the two words after the last
line shown are the next control words. Every frame must show the part of
the disk below the drive's slot and nothing else, also when the display
still reads the previous frame's control words.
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
          'arch/m68k-amiga/dosboot/bootdisk.c')

# The host has no AROS headers: supply the types the code uses.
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
#define TRUE 1
#define FALSE 0
'''

checks = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CANARY      0xa5a5
#define TOP         300     /* the disk crosses line 256 going in */
#define SLOT        (TOP - BOOTDISK_GAP)  /* the first line out of the drive */
#define HIDDEN      (SLOT - BOOTDISK_HEIGHT)
#define HSTART      0x101   /* odd: the low bit is in the second word */
#define LINES       512
#define FRAMES      1000

static UWORD chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + 16];
static struct BootDisk bd;
static UBYTE picture[BOOTDISK_HEIGHT][BOOTDISK_WIDTH];
static UWORD expected[BOOTDISK_SPRITES][BOOTDISK_HEIGHT][2];
static UBYTE showing[BOOTDISK_SPRITES][LINES];
static UWORD shown[BOOTDISK_SPRITES][LINES][2];

static void paint(void)
{
    UWORD i, x, y, s, cut;

    for (i = 0; i < BOOTDISK_RECTS; i++)
    {
        const struct BootDiskRect *r = &bootdisk_rects[i];

        assert(r->colour <= 3);
        assert(r->x0 <= r->x1 && r->x1 < BOOTDISK_WIDTH);
        assert(r->y0 <= r->y1 && r->y1 < BOOTDISK_HEIGHT);
        for (y = r->y0; y <= r->y1; y++)
            for (x = r->x0; x <= r->x1; x++)
                picture[y][x] = r->colour;
    }

    /* The top right corner is cut off at 45 degrees, like a real disk's. */
    cut = 0;
    while (cut < BOOTDISK_WIDTH && !picture[0][BOOTDISK_WIDTH - 1 - cut])
        cut++;
    assert(cut >= 3 && cut <= 8);

    for (y = 0; y < BOOTDISK_HEIGHT; y++)
    {
        for (x = 0; x < BOOTDISK_WIDTH; x++)
        {
            /* Elsewhere, the disk is solid, inside an outline. */
            int corner = x + cut > BOOTDISK_WIDTH - 1 + y;

            assert((picture[y][x] == 0) == corner);
            if (!corner &&
                (x == 0 || y == 0 || x == BOOTDISK_WIDTH - 1 ||
                 y == BOOTDISK_HEIGHT - 1 || !picture[y - 1][x] ||
                 !picture[y][x + 1]))
                assert(picture[y][x] == 1);

            s = x >> 4;
            if (picture[y][x] & 1)
                expected[s][y][0] |= 0x8000 >> (x & 15);
            if (picture[y][x] & 2)
                expected[s][y][1] |= 0x8000 >> (x & 15);
        }
    }
}

static UWORD vstart(UWORD pos, UWORD ctl)
{
    return (pos >> 8) | ((ctl & 4) << 6);
}

static UWORD vstop(UWORD ctl)
{
    return (ctl >> 8) | ((ctl & 2) << 7);
}

static UWORD hstart(UWORD pos, UWORD ctl)
{
    return ((pos & 0xff) << 1) | (ctl & 1);
}

/* Follow sprite s's stream for a frame, with the control words in posctl. */
static void display(UWORD s, const UWORD *posctl)
{
    const UWORD *stream = chip + s * BOOTDISK_WORDS;
    UWORD pos = posctl[0], ctl = posctl[1], i = 2, line, images = 0;

    memset(showing[s], 0, LINES);
    while (pos || ctl)
    {
        /* One picture per stream */
        assert(++images == 1);
        assert(hstart(pos, ctl) == HSTART + 16 * s);
        assert(!(ctl & 0x80));
        assert(vstop(ctl) > vstart(pos, ctl) && vstop(ctl) <= LINES);

        for (line = vstart(pos, ctl); line < vstop(ctl); line++, i += 2)
        {
            /* The display stays in the picture's lines of the stream. */
            assert(i < 2 + 2 * BOOTDISK_HEIGHT);
            showing[s][line] = 1;
            shown[s][line][0] = stream[i];
            shown[s][line][1] = stream[i + 1];
        }

        pos = stream[i];
        ctl = stream[i + 1];
        i += 2;
    }
}

/*
 * Does sprite s show the part of the disk below the slot, with the top of
 * the disk at line top, and nothing else? A late display may show blank
 * lines too.
 */
static int shows(UWORD s, WORD top, int late)
{
    WORD line;

    for (line = 0; line < LINES; line++)
    {
        if (line >= SLOT && line >= top && line < top + BOOTDISK_HEIGHT)
        {
            const UWORD *row = expected[s][line - top];

            if (!showing[s][line] || shown[s][line][0] != row[0] ||
                shown[s][line][1] != row[1])
                return 0;
        }
        else if (showing[s][line] &&
                 (!late || shown[s][line][0] || shown[s][line][1]))
            return 0;
    }
    return 1;
}

static void positions(void)
{
    struct BootSpritePos pos;
    UWORD posctl[2], top, rows, h;
    WORD offset;

    for (top = 0x19; top < 0x138; top++)
    {
        for (rows = 1; rows <= 64; rows += 21)
        {
            for (h = 0; h < 0x1c0; h += 0x33)
            {
                /* As MoveSprite() writes them, attached or not */
                UWORD attach = (h & 1) ? 0x80 : 0;

                posctl[0] = (top << 8) | (h >> 1);
                posctl[1] = ((top + 7) << 8) | attach | ((top & 0x100) >> 6) |
                            (((top + 7) & 0x100) >> 7) | (h & 1);
                bootdisk_ReadSprite(&pos, posctl);
                assert(pos.vstart == top);

                for (offset = -3; offset <= 3; offset += 6)
                {
                    bootdisk_SetSprite(posctl, &pos, offset, rows);
                    assert(vstart(posctl[0], posctl[1]) == top + offset);
                    assert(vstop(posctl[1]) == top + offset + rows);
                    assert(hstart(posctl[0], posctl[1]) == h);
                    assert((posctl[1] & 0x80) == attach);
                }
            }
        }

        bootdisk_SetSprite(posctl, &pos, 0, 0);
        assert(posctl[0] == 0 && posctl[1] == 0);
    }
}

/* Where the top of the disk is this frame, or HIDDEN */
static WORD locate(void)
{
    WORD line, top = HIDDEN;

    for (line = 0; line < LINES; line++)
        if (showing[0][line])
            top = line - (BOOTDISK_HEIGHT - 1);
    return top;
}

static void animation(void)
{
    UWORD previous[BOOTDISK_SPRITES][2];
    UWORD frame, s, i;
    UWORD waiting = 0, going = 0, inside = 0, cycles = 0;
    WORD top, last = TOP;
    BOOL lit;

    for (i = 0; i < 16; i++)
        chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + i] = CANARY;

    bootdisk_Init(&bd, chip);
    for (s = 0; s < BOOTDISK_SPRITES; s++)
    {
        UWORD *posctl = chip + s * BOOTDISK_WORDS;
        UWORD h = HSTART + 16 * s;

        /* As MoveSprite() leaves them for the disk waiting at TOP */
        posctl[0] = (TOP << 8) | (h >> 1);
        posctl[1] = ((TOP + BOOTDISK_HEIGHT) << 8) | ((TOP & 0x100) >> 6) |
                    (((TOP + BOOTDISK_HEIGHT) & 0x100) >> 7) | (h & 1);
        bootdisk_ReadSprite(&bd.pos[s], posctl);
    }

    for (frame = 0; frame < FRAMES; frame++)
    {
        for (s = 0; s < BOOTDISK_SPRITES; s++)
            memcpy(previous[s], chip + s * BOOTDISK_WORDS, sizeof(previous[s]));

        lit = bootdisk_Animate(&bd);

        display(0, chip);
        top = locate();
        for (s = 0; s < BOOTDISK_SPRITES; s++)
        {
            /* The disk shows below the slot, and nothing else. */
            display(s, chip + s * BOOTDISK_WORDS);
            assert(shows(s, top, 0));

            /* The interrupt was late: the display read the old words. */
            display(s, previous[s]);
            assert(shows(s, top, 1) || shows(s, last, 1));

            /* The streams keep their end. */
            assert(chip[s * BOOTDISK_WORDS + BOOTDISK_WORDS - 2] == 0);
            assert(chip[s * BOOTDISK_WORDS + BOOTDISK_WORDS - 1] == 0);
        }

        /* The drive light is on while the disk is in. */
        assert(lit == (top == HIDDEN));

        if (top == TOP)
        {
            /* Waiting below the drive */
            if (last != TOP)
            {
                assert(last == HIDDEN && inside >= 50);
                cycles++;
                waiting = going = inside = 0;
            }
            waiting++;
        }
        else if (top != HIDDEN)
        {
            /* It goes in a line per frame, without stopping. */
            assert(top == last - 1);
            assert(waiting >= 50);
            going++;
        }
        else
        {
            assert(last == HIDDEN || last == HIDDEN + 1);
            assert(inside > 0 || going == BOOTDISK_RISE - 1);
            inside++;
        }
        last = top;
    }

    assert(cycles >= 3);
    for (i = 0; i < 16; i++)
        assert(chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + i] == CANARY);
}

int main(void)
{
    paint();
    positions();
    animation();
    printf("Boot disk %ux%u in %u sprites: passed\n",
           BOOTDISK_WIDTH, BOOTDISK_HEIGHT, BOOTDISK_SPRITES);
    return 0;
}

'''

with tempfile.TemporaryDirectory(prefix='aros-bootdisk-') as temporary:
    root = pathlib.Path(temporary)
    header = root / 'exec/types.h'
    header.parent.mkdir(parents=True)
    header.write_text(types)
    unit = root / 'bootdisk_test.c'
    unit.write_text('#include ' + json.dumps(str(source)) + '\n' + checks)
    binary = root / 'bootdisk_test'
    subprocess.run(shlex.split(args.cc) + [
        '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
        '-I', str(root), str(unit), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
