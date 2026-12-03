#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Generate bootlogo_data.h, the Copperline logo of the native boot screen.

The logo is redrawn from vector outlines of its letters rather than stored
as a picture: each face is extruded downwards, outlined in black and given a
light and a dark bevel, then rasterised at the lores size used on screen.
That leaves six flat colour classes whose letter shapes repeat from row to
row, which keeps the ROM data small. The chrome colouring is not in the
bitmap at all: for every row the generator samples the average colour of
each class from the brand artwork, and the boot screen loads those colours
with a user Copper list.

Usage (a developer tool, not run by the build):

    mklogo.py copperline-logo.png > bootlogo_data.h

copperline-logo.png is assets/brand/copperline-logo.png in the Copperline
repository. Requires numpy, scipy and Pillow.
"""

import argparse
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

WIDTH = 300             # logo width in lores pixels
SUPERSAMPLE = 4         # rasterise at 4x, then take a majority per pixel
SRC_X0, SRC_X1, SRC_Y0, SRC_Y1 = 6.0, 614.0, 12.0, 118.0   # artwork crop

# Geometry in artwork pixels: faces run from y=16 to y=98, the extrusion is
# straight down. Each glyph is a list of (outline, [holes]) parts that are
# unioned.
DEPTH = 16              # extrusion depth
OUTLINE = 2.0           # black outline around face and extrusion
BEVEL = 4.5             # bevel band inside the face edge
GAP = 0.9               # black line between a face and its extrusion

CLASS_BG, CLASS_OUTLINE, CLASS_FACE, CLASS_LIGHT, CLASS_DARK, CLASS_EXTRUSION = range(6)
CLASSES = 6
COLOUR_PENS = (CLASS_FACE, CLASS_LIGHT, CLASS_DARK, CLASS_EXTRUSION)


def shift(parts, dx):
    return [([(x + dx, y) for x, y in outer], [[(x + dx, y) for x, y in h] for h in holes])
            for outer, holes in parts]


C = [([(29, 16), (84, 16), (62, 38), (43, 38), (34, 47), (34, 67), (43, 76), (67, 76),
       (80, 89), (80, 98), (31, 98), (10, 77), (10, 35)], [])]
O = [([(93, 16), (129, 16), (144, 31), (144, 83), (129, 98), (93, 98), (78, 83), (78, 31)],
      [[(105, 36), (117, 36), (120, 39), (120, 73), (117, 76), (105, 76), (102, 73), (102, 39)]])]
P = [([(146, 16), (196, 16), (208, 28), (208, 56), (195, 69), (170, 69), (170, 98), (146, 98)],
      [[(170, 38), (183, 38), (186, 41), (186, 49), (183, 52), (170, 52)]])]
E = [([(274, 16), (334, 16), (318, 32), (318, 38), (296, 38), (296, 47), (326, 47), (326, 52),
       (312, 66), (296, 66), (296, 76), (334, 76), (334, 82), (318, 98), (274, 98)], [])]
R = [([(335, 16), (384, 16), (398, 30), (398, 48), (382, 64), (399, 81), (399, 98), (378, 98),
       (358, 78), (358, 98), (335, 98)],
      [[(358, 38), (375, 38), (375, 45), (365, 55), (358, 55)]])]
L = [([(401, 16), (422, 16), (422, 76), (452, 76), (452, 83), (437, 98), (401, 98)], [])]
I = [([(455, 16), (477, 16), (477, 98), (455, 98)], [])]
N = [([(481, 16), (505, 16), (505, 98), (481, 98)], []),
     ([(520, 16), (544, 16), (544, 98), (520, 98)], []),
     ([(481, 16), (505, 16), (544, 72.9), (544, 98), (531, 98), (481, 25.0)], [])]
GLYPHS = [C, O, P, shift(P, 64), E, R, L, I, N, shift(E, 274)]


def render():
    """Return the logo as an array of colour classes, WIDTH pixels wide."""
    scale = WIDTH / (SRC_X1 - SRC_X0)
    height = int(np.ceil((SRC_Y1 - SRC_Y0) * scale))
    k = scale * SUPERSAMPLE
    w, h = WIDTH * SUPERSAMPLE, height * SUPERSAMPLE
    out = np.zeros((h, w), np.uint8)

    def mask(parts):
        img = Image.new('L', (w, h), 0)

        def tr(points):
            return [((x - SRC_X0) * k, (y - SRC_Y0) * k) for x, y in points]
        for outer, holes in parts:
            part = Image.new('L', (w, h), 0)
            pdraw = ImageDraw.Draw(part)
            pdraw.polygon(tr(outer), fill=255)
            for hole in holes:
                pdraw.polygon(tr(hole), fill=0)
            img = Image.fromarray(np.maximum(np.asarray(img), np.asarray(part)))
        return np.asarray(img) > 127

    depth = int(round(DEPTH * k))
    gap = int(round(GAP * k))
    yy, xx = np.mgrid[0:h, 0:w]
    # Letters are drawn left to right, so a letter's outline separates it
    # from the face of the letter before it where the two touch.
    for glyph in GLYPHS:
        face = mask(glyph)
        solid = face.copy()
        for t in range(1, depth + 1):
            solid[t:] |= face[:-t]
        out[ndimage.distance_transform_edt(~solid) <= OUTLINE * k] = CLASS_OUTLINE
        under = face.copy()
        for t in range(1, gap + 1):
            under[t:] |= face[:-t]
        out[solid & ~under] = CLASS_EXTRUSION
        dist, (iy, ix) = ndimage.distance_transform_edt(face, return_indices=True)
        out[face] = CLASS_FACE
        band = face & (dist <= BEVEL * k)
        # The nearest edge faces up or left: lit by the top-left light.
        lit = (ix - xx) + (iy - yy) <= 0
        out[band & lit] = CLASS_LIGHT
        out[band & ~lit] = CLASS_DARK

    blocks = out.reshape(height, SUPERSAMPLE, WIDTH, SUPERSAMPLE)
    blocks = blocks.transpose(0, 2, 1, 3).reshape(height, WIDTH, -1)
    counts = np.stack([(blocks == c).sum(-1) for c in range(CLASSES)], -1)
    return counts.argmax(-1).astype(np.uint8), scale


def sample_colours(classes, scale, artwork):
    """Average artwork colour of each class on each row, as 12-bit RGB."""
    src = np.asarray(Image.open(artwork).convert('RGBA')).astype(float) / 255
    height = classes.shape[0]
    colours = np.full((height, CLASSES, 3), np.nan)
    for y in range(height):
        sy0 = int(SRC_Y0 + y / scale)
        sy1 = int(np.ceil(SRC_Y0 + (y + 1) / scale))
        for c in COLOUR_PENS:
            acc = []
            for x in np.where(classes[y] == c)[0]:
                sx0 = int(SRC_X0 + x / scale)
                sx1 = int(np.ceil(SRC_X0 + (x + 1) / scale))
                block = src[sy0:sy1, sx0:sx1].reshape(-1, 4)
                block = block[block[:, 3] > 0.5]
                if len(block):
                    acc.append(block[:, :3].mean(0))
            if acc:
                colours[y, c] = np.mean(acc, 0)
    for c in COLOUR_PENS:
        for ch in range(3):
            col = colours[:, c, ch]
            known = ~np.isnan(col)
            col = np.interp(np.arange(height), np.where(known)[0], col[known])
            colours[:, c, ch] = ndimage.gaussian_filter1d(col, 1.0, mode='nearest')
    # Lift the bevels apart a little: the averages lose the specular edges.
    colours[:, CLASS_LIGHT] = colours[:, CLASS_LIGHT] * 0.75 + 0.25
    colours[:, CLASS_DARK] = colours[:, CLASS_DARK] * 0.8
    q = np.clip(np.round(np.nan_to_num(colours) * 15), 0, 15).astype(int)
    return (q[..., 0] << 8) | (q[..., 1] << 4) | q[..., 2]


def encode_map(classes):
    """Row opcodes: 1nnnnnnn keeps n+1 pixels of the row above,
    0cccnnnn sets n+1 pixels to class c. Minimal op count per row."""
    width = classes.shape[1]
    out = bytearray()
    prev = np.zeros(width, np.uint8)
    for row in classes:
        same = np.zeros(width + 1, int)
        run = np.zeros(width + 1, int)
        for x in range(width - 1, -1, -1):
            same[x] = same[x + 1] + 1 if row[x] == prev[x] else 0
            run[x] = run[x + 1] + 1 if x + 1 < width and row[x + 1] == row[x] else 1
        cost = [0] * (width + 1)
        choice = [None] * width
        for x in range(width - 1, -1, -1):
            cost[x] = 1 << 30
            for n in range(1, min(same[x], 128) + 1):
                if 1 + cost[x + n] < cost[x]:
                    cost[x], choice[x] = 1 + cost[x + n], 0x80 | (n - 1)
            for n in range(1, min(run[x], 16) + 1):
                if 1 + cost[x + n] < cost[x]:
                    cost[x], choice[x] = 1 + cost[x + n], (int(row[x]) << 4) | (n - 1)
        x = 0
        while x < width:
            op = choice[x]
            out.append(op)
            x += (op & 0x7f) + 1 if op & 0x80 else (op & 15) + 1
        prev = row
    return bytes(out)


def encode_colours(colours):
    """Per row: a mask of the pens that change (bit 0 = first colour pen),
    then each changed colour as a big endian 12-bit RGB word."""
    out = bytearray()
    moves = 0
    prev = None
    for row in colours:
        mask = 0
        words = bytearray()
        for bit, c in enumerate(COLOUR_PENS):
            if prev is None or row[c] != prev[c]:
                mask |= 1 << bit
                words += bytes([row[c] >> 8, row[c] & 255])
                moves += 1
        out.append(mask)
        out += words
        prev = row
    return bytes(out), moves


def c_array(name, data):
    lines = ['static const UBYTE %s[%d] =' % (name, len(data)), '{']
    for i in range(0, len(data), 16):
        lines.append('    ' + ', '.join('0x%02x' % b for b in data[i:i + 16]) + ',')
    lines.append('};')
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('artwork', help='copperline-logo.png')
    args = parser.parse_args()

    classes, scale = render()
    colours = sample_colours(classes, scale, args.artwork)
    logo = encode_map(classes)
    table, moves = encode_colours(colours)
    height = classes.shape[0]
    crc = zlib.crc32(classes.tobytes()) & 0xffffffff

    out = sys.stdout
    out.write('/*\n'
              '    Copyright (C) 2026, The AROS Development Team. All rights reserved.\n\n'
              '    Generated by mklogo.py from the Copperline brand logo. Do not edit.\n'
              '*/\n\n')
    out.write('#define BOOTLOGO_WIDTH      %d\n' % WIDTH)
    out.write('#define BOOTLOGO_HEIGHT     %d\n' % height)
    out.write('#define BOOTLOGO_CLASSES    %d\n' % CLASSES)
    out.write('#define BOOTLOGO_FIRSTPEN   %d  /* first pen with per-row colours */\n'
              % COLOUR_PENS[0])
    out.write('#define BOOTLOGO_COLOURPENS %d\n' % len(COLOUR_PENS))
    out.write('#define BOOTLOGO_MOVES      %d  /* colour changes in bootlogo_colours */\n'
              % moves)
    out.write('#define BOOTLOGO_CRC        0x%08xUL  /* CRC-32 of the decoded classes */\n\n'
              % crc)
    out.write('#ifdef BOOTLOGO_DATA\n\n')
    out.write('/* Row opcodes: 1nnnnnnn keeps n+1 pixels of the row above,\n'
              '   0cccnnnn sets n+1 pixels to class c. */\n')
    out.write(c_array('bootlogo_map', logo) + '\n\n')
    out.write('/* Per row: mask of changed colour pens, then a 12-bit RGB word for each. */\n')
    out.write(c_array('bootlogo_colours', table) + '\n\n')
    out.write('#endif /* BOOTLOGO_DATA */\n')


if __name__ == '__main__':
    main()
