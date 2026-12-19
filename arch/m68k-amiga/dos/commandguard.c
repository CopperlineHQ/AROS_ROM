/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Kingpin CD32 (European release) uses undeclared storage beyond its
    loader and packed data. Claim those bytes before the respective writes.
    Never change the executable, the caller's stack size or Exec's allocator.
*/

#include <exec/memory.h>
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
static const char guardName[] = "Kingpin CD32";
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

static APTR guardedStack(UBYTE *code, ULONG stacksize)
{
    struct MemList *ml;
    APTR workspace = code + LOADER_SIZE;

    /* The stack would otherwise occupy the decoder's scratch space. */
    if (((IPTR)workspace & MEM_BLOCKMASK) || !AllocAbs(WORKSPACE_SIZE, workspace))
        return NULL;

    ml = AllocMem(sizeof(*ml) + (ENTRY_COUNT - 1) * sizeof(struct MemEntry),
                  MEMF_PUBLIC | MEMF_CLEAR);
    if (!ml)
    {
        FreeMem(workspace, WORKSPACE_SIZE);
        return NULL;
    }

    ml->ml_Node.ln_Name = (STRPTR)guardName;
    ml->ml_NumEntries = ENTRY_COUNT;
    ml->ml_ME[WORKSPACE].me_Addr = workspace;
    ml->ml_ME[WORKSPACE].me_Length = WORKSPACE_SIZE;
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

APTR dos_AllocCommandStack(BPTR segList, ULONG stacksize)
{
    if (!isKingpin(segList))
        return AllocMem(stacksize, MEMF_ANY);

    return guardedStack(AROS_SEG_DATA(segList), stacksize);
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

    if (!ml)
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
