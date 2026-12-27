/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <string.h>

/* Save an unaligned background into a tightly packed cursor bitmap.
 * Check every row, masked planes and guards in the saved image. */
static ULONG checkCopy(struct BitMap *src, struct BitMap *dst, ULONG x, ULONG mask)
{
    ULONG failed = 0;
    for (ULONG p = 0; p < 4; ++p)
        memset(dst->Planes[p] - 2, 0x5a, 36);
    BltBitMap(src, x, 0, dst, 0, 0, 16, 16, 0xc0, mask, NULL);
    WaitBlit();
    for (ULONG p = 0; p < 4; ++p)
    {
        UWORD *out = (UWORD *)dst->Planes[p];
        if (out[-1] != 0x5a5a || out[16] != 0x5a5a)
            failed++;
        for (ULONG y = 0; y < 16; ++y)
        {
            UWORD expected = 0x5a5a;
            if (mask & (1 << p))
            {
                UBYTE *row = src->Planes[p] + y * src->BytesPerRow;
                expected = 0;
                for (ULONG bit = x; bit < x + 16; ++bit)
                    expected = (expected << 1) | ((row[bit / 8] >> (7 - (bit & 7))) & 1);
            }
            if (out[y] != expected)
                failed++;
        }
    }
    return failed;
}

int main(void)
{
    struct BitMap src, dst;
    ULONG failures = 0;
    UBYTE *data = AllocMem(4 * (640 + 36), MEMF_CHIP);

    if (!data)
        return RETURN_FAIL;
    InitBitMap(&src, 4, 320, 16);
    InitBitMap(&dst, 4, 16, 16);
    for (ULONG p = 0; p < 4; ++p)
    {
        src.Planes[p] = data + p * 640;
        dst.Planes[p] = data + 2560 + p * 36 + 2;
        for (ULONG n = 0; n < 640; ++n)
            src.Planes[p][n] = n * 17 + p * 31 + (n >> 4);
    }
    for (ULONG x = 48; x < 64; ++x)
        failures += checkCopy(&src, &dst, x, 15);
    failures += checkCopy(&src, &dst, 52, 5);
    FreeMem(data, 4 * (640 + 36));
    bug("NARROW BLIT TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
