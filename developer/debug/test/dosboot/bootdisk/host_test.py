#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Play the native Amiga boot screen's disk animation on the host.

Runs the production code (arch/m68k-amiga/dosboot/bootdisk.c) frame by
frame and follows its sprite DMA streams the way the display does: the
control words give the lines to show, and the two words after the last
line shown are the next control words. Every frame must show the part of
the disk below the drive's slot and nothing else, also when the display
still reads the previous frame's control words. A floppy disk and a round
CD take turns.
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
#define HIDDEN      (SLOT - BOOTDISK_HEIGHT)    /* no line shows */
#define HSTART      0x101   /* odd: the low bit is in the second word */
#define LINES       512
#define FRAMES      1000

static const UWORD heights[BOOTDISK_KINDS] =
{
    BOOTDISK_FLOPPY_HEIGHT, BOOTDISK_CD_HEIGHT
};

static UWORD chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + 16];
static struct BootDisk bd;
static UBYTE picture[BOOTDISK_KINDS][BOOTDISK_HEIGHT][BOOTDISK_WIDTH];
static UWORD expected[BOOTDISK_KINDS][BOOTDISK_SPRITES][BOOTDISK_HEIGHT][2];
static int known[BOOTDISK_KINDS];
static UBYTE showing[BOOTDISK_SPRITES][LINES];
static UWORD shown[BOOTDISK_SPRITES][LINES][2];

/* The disk is solid inside an outline: colour 1 next to anything else. */
static void outline(UWORD kind)
{
    UBYTE (*p)[BOOTDISK_WIDTH] = picture[kind];
    UWORD x, y, h = heights[kind];

    for (y = 0; y < h; y++)
        for (x = 0; x < BOOTDISK_WIDTH; x++)
            if (p[y][x] &&
                (x == 0 || y == 0 || x == BOOTDISK_WIDTH - 1 || y == h - 1 ||
                 !p[y - 1][x] || !p[y + 1][x] || !p[y][x - 1] ||
                 !p[y][x + 1]))
                assert(p[y][x] == 1);
}

/* The sprite words of a disk's picture */
static void expect(UWORD kind)
{
    UWORD x, y;

    for (y = 0; y < heights[kind]; y++)
    {
        for (x = 0; x < BOOTDISK_WIDTH; x++)
        {
            UWORD *row = expected[kind][x >> 4][y];
            UWORD bit = 0x8000 >> (x & 15);

            row[0] = (picture[kind][y][x] & 1) ? row[0] | bit : row[0];
            row[1] = (picture[kind][y][x] & 2) ? row[1] | bit : row[1];
        }
    }
    known[kind] = 1;
}

static void floppy(void)
{
    UBYTE (*p)[BOOTDISK_WIDTH] = picture[BOOTDISK_FLOPPY];
    UWORD i, x, y, cut;

    for (i = 0; i < BOOTDISK_FLOPPY_RECTS; i++)
    {
        const struct BootDiskRect *r = &bootdisk_floppy[i];

        assert(r->colour <= 3);
        assert(r->x0 <= r->x1 && r->x1 < BOOTDISK_WIDTH);
        assert(r->y0 <= r->y1 && r->y1 < BOOTDISK_FLOPPY_HEIGHT);
        for (y = r->y0; y <= r->y1; y++)
            for (x = r->x0; x <= r->x1; x++)
                p[y][x] = r->colour;
    }

    /* The top right corner is cut off at 45 degrees, like a real disk's. */
    cut = 0;
    while (cut < BOOTDISK_WIDTH && !p[0][BOOTDISK_WIDTH - 1 - cut])
        cut++;
    assert(cut >= 3 && cut <= 8);
    for (y = 0; y < BOOTDISK_FLOPPY_HEIGHT; y++)
        for (x = 0; x < BOOTDISK_WIDTH; x++)
            assert(!p[y][x] == (x + cut > BOOTDISK_WIDTH - 1 + y));

    /* Recessed shutter, ruled label and a band across its bottom. */
    assert(p[6][36] == 1 && p[6][24] == 3);
    assert(p[22][24] == 2 && p[23][24] == 3);
    assert(p[42][24] == 2 && p[45][24] == 3);
    outline(BOOTDISK_FLOPPY);
    expect(BOOTDISK_FLOPPY);
}

/* Measure the apparent radius across the upper right, clear of the
 * reflection. Walk from silver towards the dark edge, counting blue
 * as half coverage. Compare squared radii in half-pixel units. */
static void curve(WORD start, WORD step, WORD rows, WORD radius)
{
    UBYTE (*p)[BOOTDISK_WIDTH] = picture[BOOTDISK_CD];
    WORD centre = BOOTDISK_WIDTH / 2;
    WORD y, smallest = 32767, largest = 0;

    for (y = 0; y < rows; y++)
    {
        WORD x = start, dx = 2 * start + 1 - step, dy = 2 * y + 1, r2;
        UBYTE pen;

        assert(p[centre - 1 - y][centre + start] == 3);
        while (x >= 0 && x < centre)
        {
            pen = p[centre - 1 - y][centre + x];
            if (pen < 2)
                break;
            dx += step * (pen == 3 ? 2 : 1);
            x += step;
        }
        r2 = dx * dx + dy * dy;
        if (r2 < smallest)
            smallest = r2;
        if (r2 > largest)
            largest = r2;
    }
    /* Half a pixel of peak-to-peak variation near the nominal radius. */
    assert(largest - smallest <= 4 * radius);
}

/* The CD is round, as wide as the floppy disk, with a hole in the middle. */
static void disc(void)
{
    UBYTE (*p)[BOOTDISK_WIDTH] = picture[BOOTDISK_CD];
    UWORD x, y, solid = 0, shiny = 0;

    assert(BOOTDISK_CD_HEIGHT == BOOTDISK_WIDTH);
    for (y = 0; y < BOOTDISK_CD_HEIGHT; y++)
    {
        for (x = 0; x < BOOTDISK_WIDTH; x++)
        {
            /* Four times the squared distance from the middle */
            LONG dx = 2 * x - (BOOTDISK_WIDTH - 1);
            LONG dy = 2 * y - (BOOTDISK_CD_HEIGHT - 1);
            LONG d = dx * dx + dy * dy;

            if (d >= 4 * 32 * 32 || d < 4 * 3 * 3)
                assert(!p[y][x]);
            else if (d < 4 * 31 * 31 && d >= 4 * 6 * 6)
                assert(p[y][x]);

            /* The same shape either way up and either way round */
            assert(!p[y][x] == !p[BOOTDISK_CD_HEIGHT - 1 - y][x]);
            assert(!p[y][x] == !p[y][BOOTDISK_WIDTH - 1 - x]);
            assert(p[y][x] == p[BOOTDISK_CD_HEIGHT - 1 - y][BOOTDISK_WIDTH - 1 - x]);

            solid += p[y][x] != 0;
            shiny += p[y][x] == 3;
        }
    }
    assert(2 * shiny > solid);
    /* Opposite radial reflections stop short of the silver rim. */
    assert(p[15][15] == 2 && p[48][48] == 2);
    assert(p[15][48] == 3 && p[48][15] == 3);
    assert(p[10][10] == 3 && p[53][53] == 3);
    outline(BOOTDISK_CD);
    curve(19, 1, 18, 31);  /* outside of reflective face */
    curve(19, -1, 9, 13);  /* hub */
    curve(7, 1, 7, 11);    /* inner silver ring */
    curve(7, -1, 4, 6);    /* spindle hole */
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

/* Take a disk's picture from what the sprites show, with its top at top. */
static void capture(UWORD kind, WORD top)
{
    UWORD s, x, y;

    for (y = 0; y < heights[kind]; y++)
    {
        for (s = 0; s < BOOTDISK_SPRITES; s++)
        {
            assert(showing[s][top + y]);
            for (x = 0; x < 16; x++)
            {
                UWORD bit = 0x8000 >> x;

                picture[kind][y][16 * s + x] =
                    ((shown[s][top + y][0] & bit) ? 1 : 0) |
                    ((shown[s][top + y][1] & bit) ? 2 : 0);
            }
        }
    }
}

/*
 * Does sprite s show the part of the disk below the slot, with the top of
 * the disk at line top, and nothing else? A late display may show blank
 * lines too.
 */
static int shows(UWORD s, WORD top, UWORD kind, int late)
{
    WORD line;

    for (line = 0; line < LINES; line++)
    {
        if (line >= SLOT && line >= top && line < top + heights[kind])
        {
            const UWORD *row = expected[kind][s][line - top];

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

/* The last line sprite 0 shows, or -1 */
static WORD bottom(void)
{
    WORD line, last = -1;

    for (line = 0; line < LINES; line++)
        if (showing[0][line])
            last = line;
    return last;
}

static UWORD animation(void)
{
    UWORD previous[BOOTDISK_SPRITES][2];
    UWORD frame, s, i, kind = BOOTDISK_FLOPPY, lastkind = kind;
    UWORD waiting = 0, going = 0, inside = 0, cycles = 0;
    UWORD turns[BOOTDISK_KINDS] = { 0 };
    WORD top, last = TOP;
    BOOL lit;

    for (i = 0; i < 16; i++)
        chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + i] = CANARY;

    bootdisk_Init(&bd, chip);
    for (s = 0; s < BOOTDISK_SPRITES; s++)
    {
        UWORD *posctl = chip + s * BOOTDISK_WORDS;
        UWORD h = HSTART + 16 * s, stop = TOP + BOOTDISK_FLOPPY_HEIGHT;

        /* As MoveSprite() leaves them for the floppy disk waiting at TOP */
        posctl[0] = (TOP << 8) | (h >> 1);
        posctl[1] = (stop << 8) | ((TOP & 0x100) >> 6) |
                    ((stop & 0x100) >> 7) | (h & 1);
        bootdisk_ReadSprite(&bd.pos[s], posctl);
    }

    for (frame = 0; frame < FRAMES; frame++)
    {
        for (s = 0; s < BOOTDISK_SPRITES; s++)
            memcpy(previous[s], chip + s * BOOTDISK_WORDS, sizeof(previous[s]));

        lit = bootdisk_Animate(&bd);

        for (s = 0; s < BOOTDISK_SPRITES; s++)
            display(s, chip + s * BOOTDISK_WORDS);
        top = bottom();
        if (top < 0)
            top = HIDDEN;
        else
        {
            /* Once a disk is in, the other one comes. */
            if (last == HIDDEN)
                kind = (kind + 1) % BOOTDISK_KINDS;
            top -= heights[kind] - 1;
            if (!known[kind])
            {
                /* The first time, all of it waits. */
                assert(top == TOP);
                capture(kind, top);
                disc();
                expect(kind);
            }
        }

        for (s = 0; s < BOOTDISK_SPRITES; s++)
        {
            /* The disk shows below the slot, and nothing else. */
            display(s, chip + s * BOOTDISK_WORDS);
            assert(shows(s, top, kind, 0));

            /* The interrupt was late: the display read the old words. */
            display(s, previous[s]);
            assert(shows(s, top, kind, 1) || shows(s, last, lastkind, 1));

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
                turns[kind]++;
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
            assert(last == HIDDEN || last == SLOT - heights[kind] + 1);
            assert(inside > 0 || going == BOOTDISK_GAP + heights[kind] - 1);
            inside++;
        }
        last = top;
        lastkind = kind;
    }

    /* Both have been back more than once. */
    assert(cycles >= 4);
    for (i = 0; i < BOOTDISK_KINDS; i++)
        assert(known[i] && turns[i] >= 2);
    for (i = 0; i < 16; i++)
        assert(chip[BOOTDISK_SPRITES * BOOTDISK_WORDS + i] == CANARY);
    return cycles + 1;
}

int main(void)
{
    UWORD turns;

    floppy();
    positions();
    turns = animation();
    printf("Floppy disk and CD in %u sprites, %u turns: passed\n",
           BOOTDISK_SPRITES, turns);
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
