/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Supply a private, read-only block device to partition.library. It is
 * never registered in Exec and has no backing file or physical disk. */
#include <aros/debug.h>
#include <aros/libcall.h>
#include <exec/errors.h>
#include <exec/memory.h>
#include <libraries/partition.h>
#include <proto/exec.h>
#include <proto/partition.h>
#include <string.h>

struct PartitionBase *PartitionBase;
static struct PartitionHandle disk;
static struct PartitionBlockDevice bd;
static struct IOExtTD request;
static ULONG sectorSize;
static UBYTE extendedType;
static BOOL badMagic;
static ULONG failedBlock;

static AROS_LH1(void, BeginIO,
    AROS_LHA(struct IOStdReq *, io, A1),
    struct Device *, base, 5, TestDisk)
{
    AROS_LIBFUNC_INIT
    UBYTE *data = io->io_Data;
    ULONG block = io->io_Offset / sectorSize;

    io->io_Error = IOERR_BADLENGTH;
    if (io->io_Command == CMD_READ && io->io_Length == sectorSize &&
        !(io->io_Offset % sectorSize) && block != failedBlock)
    {
        memset(data, 0, sectorSize);
        /* Extended partition at LBA 1. Its second EBR is eight blocks
         * from the start of the extended partition, at LBA 9. */
        if (block == 0 || block == 1 || block == 9)
        {
            data[446 + 4] = block ? 0x06 : extendedType;
            data[446 + 8] = 1;
            data[446 + 12] = block ? 5 : 20;
            if (block == 1)
            {
                data[462 + 4] = extendedType;
                data[462 + 8] = 8;
                data[462 + 12] = 8;
            }
            data[510] = 0x55;
            data[511] = block && badMagic ? 0 : 0xaa;
        }
        io->io_Actual = sectorSize;
        io->io_Error = 0;
    }
    AROS_LIBFUNC_EXIT
}

static IPTR probe(struct PartitionHandle *ph)
{
    return OpenPartitionTable(ph);
}

static BOOL exercise(ULONG bytes, UBYTE type, BOOL corrupt, ULONG fail)
{
    struct PartitionHandle *ext, *child;
    struct StackSwapStruct swap;
    struct StackSwapArgs args = {0};
    static UBYTE stack[8192] __attribute__((aligned(8)));
    ULONG i, before, after, count = 0;
    BOOL valid = type != 0x06 && !corrupt && !fail;
    BOOL ok = FALSE;
    LONG rc;

    sectorSize = bytes;
    extendedType = type;
    badMagic = corrupt;
    failedBlock = fail ? fail : ~0UL;
    disk.de.de_SizeBlock = bytes / 4;
    disk.de.de_BlocksPerTrack = disk.de.de_Surfaces = 1;
    disk.de.de_HighCyl = 63;
    if (OpenPartitionTable(&disk))
        return FALSE;
    if (disk.table->type != PHPTT_MBR || IsListEmpty(&disk.table->list))
        goto done;
    ext = (struct PartitionHandle *)disk.table->list.lh_Head;
    memset(stack, 0xa5, sizeof(stack));
    swap.stk_Lower = stack;
    swap.stk_Upper = stack + sizeof(stack);
    swap.stk_Pointer = swap.stk_Upper;
    args.Args[0] = (IPTR)ext;
    /* A failed second record must release the first logical partition.
     * Our private device completes synchronously without a task switch. */
    Forbid();
    before = AvailMem(MEMF_ANY);
    rc = NewStackSwap(&swap, probe, &args);
    after = AvailMem(MEMF_ANY);
    Permit();
    for (i = 0; i < sizeof(stack) && stack[i] == 0xa5; ++i)
        ;
    bug("EBR %lu bytes, type %ld: rc %ld, stack %lu, delta %ld\n",
        bytes, (LONG)type, rc, (ULONG)sizeof(stack) - i, (LONG)(before - after));
    ok = sizeof(stack) - i <= 2048 && (valid ? !rc : rc != 0);
    if (rc)
        ok &= before == after;
    if (!rc)
    {
        ok &= ext->table->type == PHPTT_EBR;
        ForeachNode(&ext->table->list, child)
        {
            UQUAD start = 0, end = 0;
            struct TagItem tags[] = {
                {PT_STARTBLOCK, (IPTR)&start}, {PT_ENDBLOCK, (IPTR)&end}, {TAG_DONE}
            };
            GetPartitionAttrs(child, tags);
            ok &= start == 1 + 8 * count && end == start + 4;
            ++count;
        }
        ok &= count == 2;
        ClosePartitionTable(ext);
    }
done:
    ClosePartitionTable(&disk);
    return ok;
}

int main(void)
{
    APTR vectors[] = { NULL, NULL, NULL, NULL,
        AROS_SLIB_ENTRY(BeginIO, TestDisk, 5), (APTR)-1 };
    struct Library *dev = MakeLibrary(vectors, NULL, NULL, sizeof(struct Device), BNULL);
    BOOL ok = FALSE;

    if (!dev)
        return 20;
    disk.bd = &bd;
    bd.ioreq = &request;
    bd.cmdread = CMD_READ;
    request.iotd_Req.io_Device = (struct Device *)dev;
    PartitionBase = (struct PartitionBase *)OpenLibrary("partition.library", 2);
    if (PartitionBase)
    {
        ok = exercise(512, 0x05, FALSE, 0);
        ok &= exercise(4096, 0x0f, FALSE, 0);
        ok &= exercise(512, 0x06, FALSE, 0);
        ok &= exercise(512, 0x05, TRUE, 0);
        ok &= exercise(4096, 0x0f, FALSE, 1);
        ok &= exercise(512, 0x05, FALSE, 9);
        CloseLibrary((struct Library *)PartitionBase);
    }
    FreeMem((UBYTE *)dev - dev->lib_NegSize, dev->lib_NegSize + dev->lib_PosSize);
    bug("EBR STACK TEST: %s\n", ok ? "pass" : "fail");
    return ok ? 0 : 20;
}
