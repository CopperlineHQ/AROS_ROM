#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Generate bootlogo_data.h, the Copperline logo of the native boot screen.

The logo is redrawn from vector outlines of its letters rather than stored
as a picture: each face is extruded downwards, outlined in black and given a
light and a dark bevel, then rasterised at the hires size used on screen.
That leaves five flat colour classes whose letter shapes repeat from row to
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

WIDTH = 600             # logo width in hires pixels
ASPECT = 2              # two horizontal pixels per non-interlaced line
SUPERSAMPLE = 4         # samples per artwork pixel in each dimension
SRC_X0, SRC_X1, SRC_Y0, SRC_Y1 = 6.0, 614.0, 12.0, 118.0   # artwork crop

# Geometry in artwork pixels: faces run from y=16 to y=98, the extrusion is
# straight down. Each glyph is a list of (outline, [holes]) parts that are
# unioned.
DEPTH = 16              # extrusion depth
OUTLINE = 2.0           # black outline around face and extrusion
BEVEL = 4.5             # bevel band inside the face edge
GAP = 0.9               # black line between a face and its extrusion

CLASS_BG = 0
CLASS_FACE, CLASS_LIGHT, CLASS_DARK, CLASS_EXTRUSION = range(2, 6)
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
    """Count the subsamples covered by each pen in each hires pixel."""
    scale = WIDTH / (SRC_X1 - SRC_X0)
    height = int(np.ceil((SRC_Y1 - SRC_Y0) * scale / ASPECT))
    k = scale * SUPERSAMPLE
    # Keep the bevel distances in square artwork pixels until downsampling.
    w, h = WIDTH * SUPERSAMPLE, height * SUPERSAMPLE * ASPECT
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
        out[ndimage.distance_transform_edt(~solid) <= OUTLINE * k] = CLASS_BG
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

    blocks = out.reshape(height, SUPERSAMPLE * ASPECT, WIDTH, SUPERSAMPLE)
    blocks = blocks.transpose(0, 2, 1, 3).reshape(height, WIDTH, -1)
    counts = np.stack([(blocks == c).sum(-1) for c in range(CLASSES)], -1)
    return counts, scale


def sample_colours(classes, scale, artwork):
    """Average artwork colour of each class on each row, as 12-bit RGB."""
    src = np.asarray(Image.open(artwork).convert('RGBA')).astype(float) / 255
    height = classes.shape[0]
    colours = np.full((height, CLASSES, 3), np.nan)
    for y in range(height):
        sy0 = int(SRC_Y0 + y * ASPECT / scale)
        sy1 = int(np.ceil(SRC_Y0 + (y + 1) * ASPECT / scale))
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


def encode_map(counts):
    """Fit runs to the supersampled outline, resolving ambiguous edge pixels
    in favour of longer runs. Only choose colours close to the winning vote.
    A vertical or diagonal run copies the final pixels from the row above.
    """
    assert CLASSES <= 6
    height, width, _ = counts.shape
    classes = np.zeros((height, width), np.uint8)
    prev = np.zeros(width, np.uint8)
    out = bytearray()
    # Pen 1 is the sky. The outline uses the same black as the background.
    solids = [(c << 4, 16, np.full(width, c)) for c in (CLASS_BG, *COLOUR_PENS)]
    samples = SUPERSAMPLE ** 2 * ASPECT
    for y, row in enumerate(classes):
        # Match the zero guard pixels at either end of the decoder's row.
        padded = np.pad(prev, ASPECT)
        options = solids + [(0x60, 32, padded[:width]),
                            (0x80, 32, padded[-width:]),
                            (0xa0, 96, prev)]
        votes = counts[y]
        best = votes.max(axis=1)
        cost = [0] * (width + 1)
        choice = [None] * width
        runs = [(op, limit, source, (best - votes[np.arange(width), source]).tolist())
                for op, limit, source in options]
        # Minimise byte cost plus lost votes from x to the end of the row.
        # One byte costs a pixel's worth of samples. Cap the loss at each
        # pixel so a long run cannot wipe out a sharp edge.
        for x in range(width - 1, -1, -1):
            cost[x] = 1 << 30
            for op, limit, source, error in runs:
                score = samples   # cost of one opcode
                for end in range(x, min(width, x + limit)):
                    if error[end] > 3 * samples // 8:
                        break
                    score += error[end]
                    if score + cost[end + 1] < cost[x]:
                        cost[x] = score + cost[end + 1]
                        choice[x] = op + end - x, source, end + 1
        x = 0
        while x < width:
            op, source, end = choice[x]
            out.append(op)
            row[x:end] = source[x:end]
            x = end
        prev = row
    return classes, bytes(out)


def encode_colours(classes, colours):
    """Only emit Copper moves for visible changes to the chrome."""
    words = []
    previous = {}
    for y, row in enumerate(colours):
        moves = []
        for c in COLOUR_PENS:
            if c not in classes[y]:
                continue
            # Skip moves that only nudge one RGB4 component by one step.
            if c in previous:
                delta = sum(abs(((previous[c] >> n) & 15) - ((row[c] >> n) & 15))
                            for n in (0, 4, 8))
                if delta <= 1:
                    continue
            moves.append((c << 12) | int(row[c]))
            previous[c] = row[c]
        if moves:
            words.append(0xf000 | y)
            words.extend(moves)
    return words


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

    counts, scale = render()
    classes, logo = encode_map(counts)
    colours = sample_colours(classes, scale, args.artwork)
    table = encode_colours(classes, colours)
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
    out.write('#define BOOTLOGO_CRC        0x%08xUL  /* CRC-32 of the decoded classes */\n\n'
              % crc)
    out.write('#ifdef BOOTLOGO_DATA\n\n')
    out.write('/* Row opcodes: 00..5f fill 1..16 pixels with the high nibble,\n'
              '   60..7f and 80..9f copy 1..32 from x-2 or x+2 above, a0..ff copy 1..96 from above. */\n')
    out.write(c_array('bootlogo_map', logo) + '\n\n')
    out.write('#endif /* BOOTLOGO_DATA */\n\n')
    out.write('/* 0xf0yy waits for logo row yy, 0xprgb changes pen p. */\n')
    out.write('#define BOOTLOGO_COLOURS')
    for i in range(0, len(table), 8):
        out.write(' \\\n    ' + ', '.join('0x%04x' % w for w in table[i:i + 8]) + ',')
    out.write('\n')


if __name__ == '__main__':
    main()
