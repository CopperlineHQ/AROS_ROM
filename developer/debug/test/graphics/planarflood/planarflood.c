/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <devices/timer.h>
#include <exec/memory.h>
#include <graphics/layers.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/timer.h>
#include <string.h>

struct Device *TimerBase;
static ULONG failures;

static void check(BOOL condition, CONST_STRPTR what)
{
    if (!condition) {
        bug("FLOOD FAIL: %s\n", what);
        failures++;
    }
}

/* Adjacent shades separated by an outline with a one-pixel gap.
 * The right-hand island is completely enclosed. */
static UBYTE background(WORD x, WORD y)
{
    if (x == 8 || x == 54 || y == 4 || y == 26 ||
        (x == 21 && y != 12) || x == 46)
        return 32;
    return 8 | (x & 3);
}

static void exercise(struct RastPort *rp, WORD dx, WORD dy)
{
    struct BitMap *bm = rp->BitMap;
    struct TmpRas tmp;
    UBYTE *memory = AllocRaster(64, 32);
    struct EClockVal start, end;
    ULONG hz, mismatches = 0;
    WORD x, y, d;

    if (!memory) {
        check(FALSE, "temporary raster");
        return;
    }
    InitTmpRas(&tmp, memory, 8 * 32);
    rp->TmpRas = &tmp;
    WaitBlit();
    for (d = 0; d < 6; d++)
        memset(bm->Planes[d], 0, 8 * 32);
    for (y = 0; y < 32; y++)
        for (x = 0; x < 64; x++)
            for (d = 0; d < 6; d++)
                if (background(x, y) & (1 << d))
                    bm->Planes[d][8 * y + x / 8] |= 128 >> (x & 7);

    rp->Mask = 0x1c;
    SetDrMd(rp, JAM2);
    SetAPen(rp, 16);
    SetOutlinePen(rp, 32);
    hz = ReadEClock(&start);
    check(Flood(rp, 0, 11 - dx, 9 - dy), "outline fill");
    WaitBlit();
    ReadEClock(&end);
    bug("FLOOD TIME: layer %ld, %lu ticks at %lu Hz\n", (LONG)(rp->Layer != NULL),
        end.ev_lo - start.ev_lo, hz);
    check(hz && end.ev_lo - start.ev_lo < hz / 2, "fill within 500 ms on CD32");
    check(rp->Mask == 0x1c && GetAPen(rp) == 16 && GetDrMd(rp) == JAM2,
          "preserve caller's drawing state");

    for (y = 0; y < 32; y++)
        for (x = 0; x < 64; x++) {
            UBYTE expected = background(x, y);
            if (x > 8 && x < 46 && y > 4 && y < 26 && expected != 32)
                expected = 16 | (x & 3);
            for (d = 0; d < 6; d++)
                if (!!(bm->Planes[d][8 * y + x / 8] & (128 >> (x & 7))) !=
                    !!(expected & (1 << d)))
                    mismatches++;
        }
    check(!mismatches, "preserve shades, boundaries and disconnected pixels");
    rp->Mask = 0xff;
    SetAPen(rp, 5);
    check(Flood(rp, 1, 13 - dx, 12 - dy), "same-color fill");
    WaitBlit();
    check(ReadPixel(rp, 13 - dx, 25 - dy) == 5 &&
          ReadPixel(rp, 14 - dx, 12 - dy) == 18 &&
          ReadPixel(rp, 17 - dx, 12 - dy) == 17, "connected seed pen only");
    rp->TmpRas = NULL;
    FreeRaster(memory, 64, 32);
}

/* 160 disconnected runs on alternating rows exceed the span stack.
 * The intervening full rows connect all 48,000 non-boundary pixels. */
static void fragmented(void)
{
    struct BitMap bm;
    struct RastPort rp;
    struct TmpRas tmp;
    UBYTE *memory = AllocMem(24000, MEMF_CHIP | MEMF_CLEAR);
    check(memory != NULL, "fragmented bitmap storage");
    if (!memory)
        return;
    InitBitMap(&bm, 2, 320, 200);
    bm.Planes[0] = memory;
    bm.Planes[1] = memory + 8000;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    rp.TmpRas = InitTmpRas(&tmp, memory + 16000, 8000);
    SetAPen(&rp, 2);
    SetOutlinePen(&rp, 1);
    for (int pattern = 0; pattern < 2; ++pattern) {
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 40; ++x) {
                memory[y * 40 + x] = pattern ? ((y & 1) ? 0x55 : 0) : (y < 100 ? 0 : 0x55);
                memory[8000 + y * 40 + x] = 0;
            }
        check(Flood(&rp, 0, 0, 0), "fill fragmented region");
        WaitBlit();
        BOOL ok = TRUE;
        for (int i = 0; i < 8000; ++i)
            if ((memory[i] ^ memory[8000 + i]) != 0xff)
                ok = FALSE;
        check(ok, pattern ? "fill 25 percent dither" : "fill one-pixel comb");
    }
    FreeMem(memory, 24000);
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct timerequest timer = {0};
    struct BitMap bm;
    struct RastPort rp;
    struct Layer_Info *info;
    PLANEPTR data = AllocMem(6 * 256, MEMF_CHIP | MEMF_CLEAR);

    timer.tr_node.io_Message.mn_ReplyPort = port;
    timer.tr_node.io_Message.mn_Length = sizeof(timer);
    if (!port || !data || OpenDevice(TIMERNAME, UNIT_ECLOCK, &timer.tr_node, 0)) {
        check(FALSE, "test setup");
        goto done;
    }
    TimerBase = timer.tr_node.io_Device;
    InitBitMap(&bm, 6, 64, 32);
    for (int d = 0; d < 6; d++)
        bm.Planes[d] = data + 256 * d;
    InitRastPort(&rp);
    rp.BitMap = &bm;
    exercise(&rp, 0, 0);
    fragmented();

    /* A caller-constructed bitmap need not have BMF_STANDARD set. */
    bm.Flags = 0;
    info = NewLayerInfo();
    if (info) {
        struct Layer *layer = CreateUpfrontLayer(info, &bm, 5, 2, 60, 29, LAYERSIMPLE, NULL);
        if (layer) {
            exercise(layer->rp, 5, 2);
            DeleteLayer(0, layer);
        } else
            check(FALSE, "create layer");
        DisposeLayerInfo(info);
    } else
        check(FALSE, "layer information");
    CloseDevice(&timer.tr_node);
done:
    if (data)
        FreeMem(data, 6 * 256);
    if (port)
        DeleteMsgPort(port);
    bug("FLOOD TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
