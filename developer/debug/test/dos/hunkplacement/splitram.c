/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on a 512 KiB Chip + 512 KiB Slow Amiga. Keep enough non-Chip
    memory for the largest hunk alone, then verify placement, the chain,
    relocation, and recovery after a failed load.
*/
#include <aros/debug.h>
#include <dos/doshunks.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#define SMALL (96 * 1024)
#define LARGE (240 * 1024)
#define LIMIT (300 * 1024)
#define PATHNAME "RAM:splitram.hunk"
#define PACKED "RAM:splitram.packed"
#define TIGHT "RAM:splitram.tight"
#define TRUNCATED "RAM:splitram.partial"

static const ULONG image[] = {
    HUNK_HEADER, 0, 3, 0, 2, SMALL / 4, HUNKF_CHIP | 4096, LARGE / 4,
    HUNK_CODE, 1, 0, HUNK_RELOC32, 1, 2, 0, 0, HUNK_END,
    HUNK_DATA, 1, 0x12345678, HUNK_END,
    HUNK_BSS, LARGE / 4, HUNK_END
};

/* In this case placing the last hunk first would spill two smaller
 * hunks, increasing Chip use. Keep the three smaller hunks together. */
static const ULONG packed[] = {
    HUNK_HEADER, 0, 4, 0, 3, SMALL / 4, SMALL / 4, SMALL / 4, 168 * 1024 / 4,
    HUNK_CODE, 1, 0x70004e75, HUNK_END,
    HUNK_BSS, 1, HUNK_END, HUNK_BSS, 1, HUNK_END, HUNK_BSS, 1, HUNK_END
};

static BOOL fixture(CONST_STRPTR path, const ULONG *source, ULONG bytes)
{
    BPTR file = Open(path, MODE_NEWFILE);
    if (!file)
        return FALSE;
    BOOL ok = Write(file, source, bytes) == bytes;
    return Close(file) && ok;
}

/* Leave just one public extent above 4 KiB, with 3 KiB spare for
 * loading. A second 4 KiB file buffer would crowd out the hunk. */
static BOOL tightLoad(void)
{
    static const ULONG one[] = {
        HUNK_HEADER, 0, 1, 0, 0, SMALL / 4,
        HUNK_CODE, 1, 0x70004e75, HUNK_END
    };
    struct MemEntry blocks[32];
    ULONG n = 0, bytes;
    BPTR seg = BNULL;

    if (!fixture(TIGHT, one, sizeof(one)))
        return FALSE;
    while ((bytes = AvailMem(MEMF_PUBLIC | MEMF_LARGEST)) >= 4096 && n < 32)
    {
        blocks[n].me_Addr = AllocMem(bytes, MEMF_PUBLIC);
        if (!blocks[n].me_Addr)
            break;
        blocks[n++].me_Length = bytes;
    }
    if (n && bytes < 4096 && blocks[0].me_Length > SMALL + 3072)
    {
        blocks[0].me_Length -= SMALL + 3072;
        FreeMem((UBYTE *)blocks[0].me_Addr + blocks[0].me_Length, SMALL + 3072);
        seg = LoadSeg(TIGHT);
        if (seg)
            UnLoadSeg(seg);
    }
    while (n)
    {
        --n;
        FreeMem(blocks[n].me_Addr, blocks[n].me_Length);
    }
    DeleteFile(TIGHT);
    return seg != BNULL;
}

int main(void)
{
    ULONG largest;
    APTR held = NULL;
    BOOL loaded = FALSE, placed = FALSE, recovered = FALSE, kept = FALSE;
    BPTR seg;

    BOOL tight = tightLoad();
    bug("SPLIT RAM: tight load %ld\n", (LONG)tight);
    if (!fixture(PATHNAME, image, sizeof(image)) ||
        !fixture(PACKED, packed, sizeof(packed)) ||
        !fixture(TRUNCATED, image, sizeof(image) - 2 * sizeof(ULONG)))
        goto done;
    largest = AvailMem(MEMF_FAST | MEMF_LARGEST);
    if (largest <= LIMIT || !(held = AllocMem(largest - LIMIT, MEMF_FAST)))
        goto done;

    /* Invalid body after allocation of the header's three hunks. */
    seg = LoadSeg(TRUNCATED);
    if (seg)
    {
        UnLoadSeg(seg);
        goto done;
    }
    recovered = AvailMem(MEMF_FAST | MEMF_LARGEST) >= LARGE + 8;

    seg = LoadSeg(PATHNAME);
    if (!seg)
        bug("SPLIT RAM: LoadSeg failed with %ld\n", IoErr());
    if (seg)
    {
        BPTR data = AROS_SEG_NEXT(seg);
        BPTR bss = data ? AROS_SEG_NEXT(data) : BNULL;
        bug("SPLIT RAM: segments %lx %lx %lx, relocated %lx, data %lx\n",
            (ULONG)seg, (ULONG)data, (ULONG)bss, *(ULONG *)AROS_SEG_DATA(seg),
            data ? *(ULONG *)AROS_SEG_DATA(data) : 0);
        loaded = bss && !AROS_SEG_NEXT(bss) &&
            *(ULONG *)AROS_SEG_DATA(seg) == (ULONG)AROS_SEG_DATA(bss) &&
            *(ULONG *)AROS_SEG_DATA(data) == 0x12345678 &&
            *(ULONG *)AROS_SEG_DATA(bss) == 0;
        placed = loaded && (TypeOfMem(AROS_SEG_DATA(data)) & MEMF_CHIP) &&
            (TypeOfMem(AROS_SEG_DATA(bss)) & MEMF_FAST) &&
            (TypeOfMem(AROS_SEG_DATA(seg)) & MEMF_CHIP);
        UnLoadSeg(seg);
        recovered &= AvailMem(MEMF_FAST | MEMF_LARGEST) >= LARGE + 8;
    }

    seg = LoadSeg(PACKED);
    if (seg)
    {
        BPTR part = seg;
        ULONG i;
        for (i = 0; i < 3 && part && (TypeOfMem(AROS_SEG_DATA(part)) & MEMF_FAST); ++i)
            part = AROS_SEG_NEXT(part);
        kept = i == 3 && part && (TypeOfMem(AROS_SEG_DATA(part)) & MEMF_CHIP);
        UnLoadSeg(seg);
    }

done:
    if (held)
        FreeMem(held, largest - LIMIT);
    DeleteFile(PATHNAME);
    DeleteFile(TRUNCATED);
    DeleteFile(PACKED);
    bug("SPLIT RAM: load %ld placement %ld recovery %ld packed %ld\n",
        (LONG)loaded, (LONG)placed, (LONG)recovered, (LONG)kept);
    return tight && loaded && placed && recovered && kept ? RETURN_OK : RETURN_FAIL;
}
