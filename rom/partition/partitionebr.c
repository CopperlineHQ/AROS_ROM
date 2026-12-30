/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

*/

#include <exec/memory.h>
#include <exec/types.h>
#include <libraries/partition.h>
#include <proto/exec.h>
#include <proto/partition.h>
#include <proto/utility.h>

#include "partition_types.h"
#include "partition_support.h"
#include "partitionmbr.h"
#include "platform.h"
#include "debug.h"

static LONG PartitionEBRCheckPartitionTable
    (
        struct Library *PartitionBase,
        struct PartitionHandle *root
    )
{
    struct MBR *ebr = (struct MBR *)root->buffer;
    struct PartitionType type;
    struct TagItem tags[] = {{PT_TYPE, (IPTR)&type}, {TAG_DONE, 0}};

    /* The handle owns a sector buffer, as for RDB. Check the size in
     * longwords before readBlock converts it to bytes. */
    if (!root->root || !root->root->table || root->root->table->type != PHPTT_MBR ||
        root->de.de_SizeBlock < sizeof(*ebr) / 4 ||
        root->de.de_SizeBlock > sizeof(root->buffer) / 4)
        return 0;

    GetPartitionAttrs(root, tags);
    if (type.id_len != 1 || (type.id[0] != MBRT_EXTENDED && type.id[0] != MBRT_EXTENDED2))
        return 0;

    return readBlock(PartitionBase, root, 0, ebr) == 0 &&
           AROS_LE2WORD(ebr->magic) == MBR_MAGIC;
}

static LONG PartitionEBROpenPartitionTable
    (
        struct Library *PartitionBase,
        struct PartitionHandle *root
    )
{
    struct MBR *ebr = (struct MBR *)root->buffer;
    ULONG block_no = 0;

    /* The probe checked the buffer size. Each new handle copies the
     * fields it needs before the next record overwrites the buffer. */
    NEWLIST(&root->table->list);
    do
    {
        ULONG count;

        if (readBlock(PartitionBase, root, block_no, ebr) != 0 ||
            AROS_LE2WORD(ebr->magic) != MBR_MAGIC)
            goto failed;

        count = MBRGetLE32(&ebr->pcpt[0].count_sector);
        if (count)
        {
            struct PartitionHandle *ph = PartitionEBRNewHandle(PartitionBase, root,
                ebr->pcpt[0].type, block_no + MBRGetLE32(&ebr->pcpt[0].first_sector),
                count, block_no);
            if (!ph)
                goto failed;
            Enqueue(&root->table->list, &ph->ln);
        }
        block_no = MBRGetLE32(&ebr->pcpt[1].first_sector);
    } while (block_no);
    return 0;

failed:
    /* OpenPartitionTable discards the table itself on failure. Release
     * any logical partitions we have already linked into it. */
    PartitionFreeHandles(PartitionBase, &root->table->list, sizeof(struct EBRData));
    return 1;
}

static void PartitionEBRClosePartitionTable
    (
        struct Library *PartitionBase,
        struct PartitionHandle *root
    )
{
    PartitionFreeHandles(PartitionBase, &root->table->list, sizeof(struct EBRData));
}

static LONG PartitionEBRGetPartitionTableAttr(struct Library *PartitionBase,
    struct PartitionHandle *root, const struct TagItem *tag)
{
    switch (tag->ti_Tag)
    {
    case PTT_MAXLEADIN:
        *((LONG *)tag->ti_Data) = root->de.de_BlocksPerTrack;
        return TRUE;
    }

    return 0;
}

static LONG PartitionEBRGetPartitionAttr(struct Library *PartitionBase,
    struct PartitionHandle *ph, const struct TagItem *tag)
{
    struct EBRData *data = (struct EBRData *)ph->data;

    switch (tag->ti_Tag)
    {
    case PT_TYPE:
        PTYPE(tag->ti_Data)->id[0]  = data->type;
        PTYPE(tag->ti_Data)->id_len = 1;
        return TRUE;

    case PT_STARTBLOCK:
        *((UQUAD *)tag->ti_Data) = data->block_no;
        return TRUE;

    case PT_ENDBLOCK:
        *((UQUAD *)tag->ti_Data) = data->block_no + data->block_count - 1;
        return TRUE;
    }

    return 0;
}

static const struct PartitionAttribute PartitionEBRPartitionTableAttrs[]=
{
    {PTT_TYPE,           PLAM_READ},
    {PTT_RESERVED,       PLAM_READ},
    {PTT_MAXLEADIN,      PLAM_READ},
    {TAG_DONE,           0}
};

static const struct PartitionAttribute PartitionEBRPartitionAttrs[]=
{
    {PT_GEOMETRY,  PLAM_READ},
    {PT_TYPE,      PLAM_READ | PLAM_WRITE},
    {PT_DOSENVEC,  PLAM_READ | PLAM_WRITE},
    {PT_POSITION,  PLAM_READ},
    {PT_LEADIN,    PLAM_READ},
    {PT_STARTBLOCK, PLAM_READ},
    {PT_ENDBLOCK,   PLAM_READ},
    {TAG_DONE, 0}
};

const struct PTFunctionTable PartitionEBR =
{
    PHPTT_EBR,
    "PC-EBR",
    PartitionEBRCheckPartitionTable,
    PartitionEBROpenPartitionTable,
    PartitionEBRClosePartitionTable,
    PartitionEBRGetPartitionTableAttr,
    PartitionEBRGetPartitionAttr,
    PartitionEBRPartitionTableAttrs,
    PartitionEBRPartitionAttrs,
    NULL
};
