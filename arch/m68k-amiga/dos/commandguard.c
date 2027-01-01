/*
    Copyright (C) 2026-2027, The AROS Development Team. All rights reserved.

    Native DOS stack placement and compatibility for CD32 loaders.
    Kingpin, Syndicate and Project-X need adjacent storage. Total Carnage
    needs a larger sample buffer and one relocated reference to it.
*/

#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/memheaderext.h>
#include <proto/exec.h>
#include <dos/dos.h>
#include "dos_platform.h"

#define LOADER_SIZE     23168
#define WORKSPACE_SIZE  20736
#define ALLOCATION_SIZE 606672
#define TAIL_SIZE       8

/* FNV-1a of the entire original HUNK_CODE payload. Undo the single hunk's
 * RELOC32 entries in the hash only, so placement in Chip RAM is immaterial.
 * These are byte offsets, including longwords on two-byte boundaries. */
static BOOL isKingpin(BPTR seg)
{
    static const UWORD relocations[] = {
        0x0aec, 0x0c2c, 0x0c38, 0x187c, 0x1882, 0x18a8, 0x1ed6, 0x1eda,
        0x1ede, 0x1ee2, 0x1ee6, 0x1eea, 0x1eee, 0x1ef2, 0x1ef6, 0x1efa,
        0x1efe, 0x1f02, 0x1f06, 0x1f0a, 0x1f0e, 0x1f12, 0x1f16, 0x1f1a,
        0x1f1e, 0x33ae, 0x4134, 0x4178, 0x42ac, 0x43f0, 0x48f6, 0x4b80,
        0x4b84, 0x4b8a, 0x4b8e, 0x4b94, 0x4b98, 0x4b9e, 0x4ba4, 0x4bae,
        0x4bb2, 0x4bb8, 0x4bbc, 0x4bc2, 0x4bc6, 0x4bcc, 0x4bd2, 0x4bd6,
        0x4bdc, 0x4be0, 0x4be6, 0x4bea, 0x4bf0, 0x4bf4, 0x4bfa, 0x4c00,
        0x4c04, 0x4c0a, 0x4c0e, 0x4c14, 0x4c18, 0x4c1e, 0x4c22, 0x4c28,
        LOADER_SIZE
    };
    const UWORD *reloc = relocations;
    const UBYTE *code = AROS_SEG_DATA(seg);
    ULONG hash = 2166136261UL;
    ULONG i = 0;

    /* Resident entry stubs may have no allocation header. Check the
     * entry instruction before looking behind the segment link. */
    if (AROS_SEG_NEXT(seg) || *(const UWORD *)code != 0x41fa ||
        AROS_SEG_SIZE(seg) != AROS_SEG_MEMSIZE4LEN(LOADER_SIZE))
        return FALSE;

    while (i < LOADER_SIZE)
    {
        if (i == *reloc)
        {
            ULONG value = *(const ULONG *)(code + i) - (IPTR)code;
            int shift;

            for (shift = 24; shift >= 0; shift -= 8)
                hash = (hash ^ (UBYTE)(value >> shift)) * 16777619UL;
            i += 4;
            reloc++;
        }
        else
            hash = (hash ^ code[i++]) * 16777619UL;
    }
    return hash == 0x5cf2d84c;
}

/* Store the reservations in the owning task's standard memory list.
 * FreeEntry releases them together on return or task removal. The name
 * pointer is a private identity, never a string supplied by the program. */
static const char guardName[] = "CD32 command guard";
enum { STACK, WORKSPACE, TAIL, ENTRY_COUNT };

static struct MemList *findGuard(struct Task *task, APTR stack)
{
    struct Node *node;

    for (node = task->tc_MemEntry.lh_Head; node->ln_Succ; node = node->ln_Succ)
    {
        struct MemList *ml = (struct MemList *)node;
        if (node->ln_Name == guardName && ml->ml_NumEntries == ENTRY_COUNT &&
            ml->ml_ME[STACK].me_Addr == stack)
            return ml;
    }
    return NULL;
}

static APTR guardedStack(APTR workspace, ULONG bytes, ULONG stacksize)
{
    struct MemList *ml;

    /* Claim the workspace before the stack can occupy it. */
    if (((IPTR)workspace & MEM_BLOCKMASK) || !AllocAbs(bytes, workspace))
        return NULL;

    ml = AllocMem(sizeof(*ml) + (ENTRY_COUNT - 1) * sizeof(struct MemEntry),
                  MEMF_PUBLIC | MEMF_CLEAR);
    if (!ml)
    {
        FreeMem(workspace, bytes);
        return NULL;
    }

    ml->ml_Node.ln_Name = (STRPTR)guardName;
    ml->ml_NumEntries = ENTRY_COUNT;
    ml->ml_ME[WORKSPACE].me_Addr = workspace;
    ml->ml_ME[WORKSPACE].me_Length = bytes;
    ml->ml_ME[STACK].me_Addr = AllocMem(stacksize, MEMF_ANY);
    if (!ml->ml_ME[STACK].me_Addr)
    {
        FreeEntry(ml);
        return NULL;
    }
    ml->ml_ME[STACK].me_Length = stacksize;
    AddHead(&FindTask(NULL)->tc_MemEntry, &ml->ml_Node);
    return ml->ml_ME[STACK].me_Addr;
}

/* Total Carnage's CD.AM places its level samples past its final BSS.
 * Its first level needs 477060 bytes including decoded samples. */
#define CARNAGE_BUFFER 480000

static BOOL prepareCarnageSamples(BPTR seg)
{
    static const ULONG sizes[] = { 2824, 112, 437400, 512, 460000 };
    /* CD.AM's RELOC32 entries in code order, with target hunk indices.
     * Undo relocation only for the FNV-1a hash of the whole code hunk. */
    static const struct { UWORD offset, target; } relocations[] = {
        { 0x000e, 2 }, { 0x0014, 2 }, { 0x001a, 2 }, { 0x001e, 2 },
        { 0x0024, 4 }, { 0x0028, 2 }, { 0x0032, 1 }, { 0x0044, 2 },
        { 0x004a, 1 }, { 0x006c, 2 }, { 0x0074, 2 }, { 0x0082, 0 },
        { 0x0094, 1 }, { 0x009a, 2 }, { 0x00a4, 0 }, { 0x00b0, 2 },
        { 0x00ba, 0 }, { 0x00c8, 2 }, { 0x00ce, 2 }, { 0x00e0, 2 },
        { 0x00ee, 2 }, { 0x00f4, 2 }, { 0x00fa, 2 }, { 0x0100, 2 },
        { 0x0106, 0 }, { 0x010c, 1 }, { 0x0112, 1 }, { 0x011c, 2 },
        { 0x0122, 1 }, { 0x0136, 2 }, { 0x0140, 2 }, { 0x014a, 2 },
        { 0x0158, 2 }, { 0x0162, 2 }, { 0x016c, 2 }, { 0x017a, 2 },
        { 0x018a, 2 }, { 0x019e, 2 }, { 0x01b4, 2 }, { 0x01c4, 2 },
        { 0x01d8, 2 }, { 0x01ee, 2 }, { 0x0202, 2 }, { 0x0252, 2 },
        { 0x025e, 2 }, { 0x0272, 2 }, { 0x0286, 2 }, { 0x029a, 2 },
        { 0x02ae, 1 }, { 0x02f2, 0 }, { 0x0398, 0 }, { 0x039e, 0 },
        { 0x0a32, 2 }, { 0x0a38, 2 }, { 0x0a3e, 2 }, { 0x0a44, 2 },
        { 0x0a4a, 2 }, { 0x0a50, 2 }, { 0x0a5a, 2 }, { 0x0a68, 2 },
        { 0x0a72, 2 }, { 0x0a7c, 2 }, { 0x0a88, 2 }, { 0x0a98, 2 },
        { 0x0aa6, 2 }, { 0x0aac, 2 }, { 0x0ab2, 2 }, { 0x0abc, 2 },
        { 0x0ac6, 2 }, { 0x0acc, 2 }, { 0x0ad6, 2 }, { 0x0ade, 2 },
        { 0x0aee, 2 }
    };
    BPTR hunks[sizeof(sizes) / sizeof(sizes[0])], current = seg;
    UBYTE *code = AROS_SEG_DATA(seg);
    ULONG i, offset = 0, hash = 2166136261UL;

    /* Resident entry stubs need not have an allocation prefix. */
    if (!AROS_SEG_NEXT(seg) || *(const UWORD *)code != 0x48e7)
        return TRUE;
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
    {
        if (!current || AROS_SEG_DATALEN(current) != sizes[i])
            return TRUE;
        hunks[i] = current;
        current = AROS_SEG_NEXT(current);
    }
    if (current || *(const ULONG *)(code + 0x24) != (IPTR)AROS_SEG_DATA(hunks[4]))
        return TRUE;

    for (i = 0; i < sizeof(relocations) / sizeof(relocations[0]); i++)
    {
        ULONG value;
        int shift;
        while (offset < relocations[i].offset)
            hash = (hash ^ code[offset++]) * 16777619UL;
        value = *(const ULONG *)(code + offset) -
            (IPTR)AROS_SEG_DATA(hunks[relocations[i].target]);
        for (shift = 24; shift >= 0; shift -= 8)
            hash = (hash ^ (UBYTE)(value >> shift)) * 16777619UL;
        offset += 4;
    }
    while (offset < sizes[0])
        hash = (hash ^ code[offset++]) * 16777619UL;
    if (hash == 0x14b36f1d)
    {
        struct AROSSegment *replacement = AllocMem(
            AROS_SEG_MEMSIZE4LEN(CARNAGE_BUFFER), MEMF_CHIP | MEMF_CLEAR);
        if (!replacement)
            return FALSE;
        replacement->seg_Size = AROS_SEG_MEMSIZE4LEN(CARNAGE_BUFFER);
        CopyMem(AROS_SEG_DATA(hunks[4]), replacement->seg_Data, sizes[4]);
        /* Update the only reference to the final hunk. UnLoadSeg owns
         * the replacement and its new size prevents repeat resizing. */
        *(ULONG *)(code + 0x24) = (IPTR)replacement->seg_Data;
        AROS_SEG_NEXT(hunks[3]) = AROS_SEG_TOBPTR(replacement);
        CacheClearU();
        FreeMem(AROS_SEG_BASE(hunks[4]), AROS_SEG_SIZE(hunks[4]));
    }
    return TRUE;
}

/* Syndicate's intro and Project-X Main clear the first longword of each sample.
 * The final empty samples start just beyond the last Chip RAM hunk.
 * On a 2 MiB CD32 that longword can be the next free chunk's link. */
static APTR playerSampleEnd(BPTR seg)
{
    static const ULONG syndicate[] = { 20072, 868, 519452, 420464 };
    static const ULONG projectX[] = { 0x3900, 0x98, 0x1d2f0 };
    const ULONG *sizes;
    const UBYTE *code = AROS_SEG_DATA(seg);
    ULONG count, reference, offset, first, limit, expected;
    ULONG i, hash = 2166136261UL;

    if (!AROS_SEG_NEXT(seg))
        return NULL;
    switch (*(const UWORD *)code)
    {
        case 0x48e7:
            sizes = syndicate;
            count = sizeof(syndicate) / sizeof(*syndicate);
            reference = 0x3a42;
            offset = 0x43aca;
            first = 0x3a4c;
            limit = 0x3aa2;
            expected = 0x2c0bc1f5UL;
            break;
        case 0x4ef9:
            sizes = projectX;
            count = sizeof(projectX) / sizeof(*projectX);
            reference = 0x1744;
            offset = 0;
            first = 0x174e;
            limit = 0x1796;
            expected = 0xfe61711cUL;
            break;
        default:
            return NULL;
    }

    for (i = 0; i < count; i++)
    {
        if (!seg || AROS_SEG_DATALEN(seg) != sizes[i])
            return NULL;
        if (i + 1 < count)
            seg = AROS_SEG_NEXT(seg);
    }
    /* Check the relocated module address, then fingerprint the
     * position-independent pattern scan and sample initialization loop. */
    if (AROS_SEG_NEXT(seg) ||
        *(const ULONG *)(code + reference) != (IPTR)AROS_SEG_DATA(seg) + offset)
        return NULL;
    for (i = first; i < limit; i++)
        hash = (hash ^ code[i]) * 16777619UL;
    if (hash != expected)
        return NULL;

    return (UBYTE *)AROS_SEG_DATA(seg) + AROS_SEG_DATALEN(seg);
}

static ULONG commandStackFlags(void);

APTR dos_AllocCommandStack(BPTR segList, ULONG stacksize)
{
    APTR sampleEnd;

    if (!prepareCarnageSamples(segList))
        return NULL;
    if (isKingpin(segList))
        return guardedStack((UBYTE *)AROS_SEG_DATA(segList) + LOADER_SIZE,
                            WORKSPACE_SIZE, stacksize);

    sampleEnd = playerSampleEnd(segList);
    if (sampleEnd)
        return guardedStack(sampleEnd, MEM_BLOCKMASK + 1, stacksize);

    return AllocMem(stacksize, commandStackFlags());
}

static ULONG commandStackFlags(void)
{
    /* Use the high space left by the boot stack on small machines.
     * On a 512+512 KiB A500 a command stack can split Slow RAM and
     * force a later public allocation into scarce Chip RAM. Keep the
     * normal bank priority and only change placement within the bank. */
    ULONG total = AvailMem(MEMF_PUBLIC | MEMF_TOTAL);
    return total <= 1024 * 1024 && SysBase->MaxLocMem <= 512 * 1024
        ? MEMF_REVERSE : MEMF_ANY;
}

/* A long-lived CLI process can strand free space at either end of a bank.
 * Use the smallest suitable gap in the first eligible bank, so a future
 * large public allocation is less likely to spill into Chip RAM. */
APTR dos_AllocCLIStack(ULONG size)
{
    struct MemHeader *mh;
    APTR stack = NULL;

    if (commandStackFlags() != MEMF_ANY)
    {
        /* Keep the native Exec memory list stable until AllocAbs claims
         * the range. Let Exec handle managed banks and allocation failure. */
        Forbid();
        ForeachNode(&SysBase->MemList, mh)
        {
            struct MemChunk *chunk, *best = NULL;

            if (!(mh->mh_Attributes & MEMF_PUBLIC))
                continue;
            if (IsManagedMem(mh))
                break;
            if (mh->mh_Free < size)
                continue;

            for (chunk = mh->mh_First; chunk; chunk = chunk->mc_Next)
            {
                if (chunk->mc_Bytes >= size &&
                    (!best || chunk->mc_Bytes < best->mc_Bytes))
                    best = chunk;
            }
            if (best)
            {
                stack = AllocAbs(size, best);
                break;
            }
        }
        Permit();
    }
    return stack ? stack : AllocMem(size, MEMF_PUBLIC);
}

void dos_FreeCommandStack(APTR stack, ULONG stacksize)
{
    struct MemList *ml = findGuard(FindTask(NULL), stack);

    if (ml)
    {
        Remove(&ml->ml_Node);
        FreeEntry(ml);
    }
    else
        FreeMem(stack, stacksize);
}

BOOL dos_GuardPackedRead(BPTR file, APTR buffer)
{
    struct Task *task = FindTask(NULL);
    struct MemList *ml = findGuard(task, task->tc_SPLower);
    const UBYTE *code;
    IPTR base;
    APTR tail;

    if (!ml || ml->ml_ME[WORKSPACE].me_Length != WORKSPACE_SIZE)
        return TRUE;

    /* Match the live packed-buffer descriptor and file handle. The loader
     * puts the data 12 bytes after its rounded-down size difference, so the
     * final three bytes would land on the following free chunk's link. */
    code = (const UBYTE *)ml->ml_ME[WORKSPACE].me_Addr - LOADER_SIZE;
    base = *(const ULONG *)(code + 0x33a6);
    if (*(const ULONG *)(code + 0x33aa) != ALLOCATION_SIZE ||
        *(const BPTR *)(code + 0x33b2) != file ||
        (IPTR)buffer != base + ALLOCATION_SIZE + 3 - KINGPIN_PACKED_SIZE)
        return TRUE;

    if (!base || (base & MEM_BLOCKMASK) || base > ~(IPTR)0 - ALLOCATION_SIZE - TAIL_SIZE)
        return FALSE;
    tail = (APTR)(base + ALLOCATION_SIZE);
    if (!ml->ml_ME[TAIL].me_Addr)
    {
        ml->ml_ME[TAIL].me_Addr = AllocAbs(TAIL_SIZE, tail);
        ml->ml_ME[TAIL].me_Length = TAIL_SIZE;
    }
    return ml->ml_ME[TAIL].me_Addr == tail;
}
