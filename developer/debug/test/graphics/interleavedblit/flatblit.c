/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <string.h>

/* A five-plane display stored in scanline order. During a copy the caller
 * temporarily uses the distance between planes as the stride, retaining
 * the original number of display rows. */
enum { stride = 40, rows = 200, depth = 5, size = stride * rows * depth,
       guard = 4096, span = size + 2 * guard };
static UBYTE expected[span];

static void setup(struct BitMap *bm, UBYTE *data)
{
    InitBitMap(bm, depth, stride * 8, rows);
    bm->Flags = BMF_STANDARD;
    for (ULONG p = 0; p < depth; ++p)
        bm->Planes[p] = data + p * stride;
}

static ULONG check(const char *name, struct BitMap *src, struct BitMap *dst,
    WORD sx, WORD sy, WORD dx, WORD dy, WORD width, WORD height,
    UBYTE mask, WORD copied)
{
    UBYTE *start = dst->Planes[0] - guard;
    ULONG offset = mask == 2 ? stride : 0;
    struct BitMap oldsrc = *src, olddst = *dst;
    LONG planes;

    memset(start, 0x5a, span);
    memset(expected, 0x5a, span);
    for (WORD y = 0; y < copied; y++)
        memcpy(expected + guard + offset + (dy + y) * stride + dx / 8,
               src->Planes[0] + offset + (sy + y) * stride + sx / 8, width / 8);
    planes = BltBitMap(src, sx, sy, dst, dx, dy, width, height, 0xc0, mask, NULL);
    WaitBlit();
    if (planes != (copied ? 1 : 0) || memcmp(src, &oldsrc, sizeof(*src)) ||
        memcmp(dst, &olddst, sizeof(*dst)))
    {
        bug("FLAT BLIT FAIL: %s plane count %ld or changed header\n", name, planes);
        return 1;
    }

    /* Check every byte, including untouched rows and both guard regions. */
    if (memcmp(start, expected, span))
    {
        bug("FLAT BLIT FAIL: %s pixels or guards\n", name);
        return 1;
    }
    return 0;
}

int main(void)
{
    UBYTE *data = AllocMem(2 * span, MEMF_CHIP);
    struct BitMap src = {0}, dst = {0};
    ULONG failures = 0;

    if (!data)
        return 20;
    setup(&src, data + guard);
    setup(&dst, data + span + guard);
    for (ULONG i = 0; i < span; ++i)
        data[i] = (i * 13 + i / stride * 7) & 255;

    failures += check("full", &src, &dst, 0, 0, 0, 0, 320, 1000, 1, 1000);
    failures += check("panel", &src, &dst, 256, 680, 256, 680, 64, 320, 1, 320);
    failures += check("offset", &src, &dst, 0, 275, 56, 480, 56, 240, 1, 240);
    failures += check("ordinary", &src, &dst, 0, 0, 16, 5, 64, 10, 1, 10);
    failures += check("mask", &src, &dst, 0, 0, 0, 195, 32, 10, 2, 5);
    failures += check("last source", &src, &dst, 0, 995, 0, 0, 32, 10, 1, 5);
    failures += check("last destination", &src, &dst, 0, 0, 0, 995, 32, 10, 1, 5);
    failures += check("partial row", &src, &dst, 0, 0, 0, 195, 32, 6, 1, 5);
    failures += check("past end", &src, &dst, 0, 0, 0, 1000, 32, 5, 1, 0);

    /* A separate last plane on either side invalidates the flat view. */
    src.Planes[4] += 2;
    failures += check("source", &src, &dst, 0, 195, 0, 0, 64, 10, 1, 5);
    src.Planes[4] -= 2;
    dst.Planes[4] += 2;
    failures += check("destination", &src, &dst, 0, 0, 0, 195, 64, 10, 1, 5);
    dst.Planes[4] -= 2;
    src.Flags |= BMF_INTERLEAVED;
    dst.Flags |= BMF_INTERLEAVED;
    failures += check("interleaved", &src, &dst, 0, 0, 0, 195, 32, 10, 1, 5);

    FreeMem(data, 2 * span);
    bug("FLAT BLIT TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
