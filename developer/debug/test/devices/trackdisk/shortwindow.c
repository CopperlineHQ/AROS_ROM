/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run from a scratch DD boot disk at normal drive speed on an A500
 * with 512 KiB Chip and 512 KiB Slow. Only read the disk. */
#include <aros/debug.h>
#include <devices/trackdisk.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define SECTORS 11
#define BYTES 512
#define TRACK 140

static UBYTE reference[2][SECTORS][BYTES], data[BYTES];
static struct { APTR block; ULONG size; } held[64];

static BOOL read_sectors(struct IOStdReq *io, ULONG first, APTR buffer, ULONG bytes)
{
    io->io_Command = CMD_READ;
    io->io_Offset = first * BYTES;
    io->io_Data = buffer;
    io->io_Length = bytes;
    return !DoIO((struct IORequest *)io) && io->io_Actual == bytes;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(struct IOExtTD)) : NULL;
    ULONG largest, n = 0, reads = 0, failed = 0;
    BOOL ok = FALSE;

    if (!io || OpenDevice("trackdisk.device", 0, (struct IORequest *)io, 0))
        goto done;
    if (!read_sectors(io, TRACK * SECTORS, reference, sizeof(reference)))
        goto close;

    /* Only the reserved DMA window can fit. Each new read must use a
     * different track, so the previous decoded track cannot satisfy it. */
    while ((largest = AvailMem(MEMF_CHIP | MEMF_LARGEST)) > 1024 && n < 64)
    {
        ULONG size = largest - 1024;
        APTR ptr = AllocMem(size, MEMF_CHIP | MEMF_NO_EXPUNGE);
        if (!ptr)
            break;
        held[n].block = ptr;
        held[n++].size = size;
    }
    if (!n || largest > 1024)
        goto release;

    for (ULONG i = 0; i < SECTORS; i++)
    {
        ULONG sector = (i + 5) % SECTORS;
        for (ULONG side = 0; side < 2; side++)
        {
            memset(data, 0xa5, BYTES);
            if (!read_sectors(io, (TRACK + side) * SECTORS + sector, data, BYTES) ||
                memcmp(data, reference[side][sector], BYTES))
            {
                bug("SHORT WINDOW FAIL: track %lu sector %lu error %ld\n",
                    TRACK + side, sector, (LONG)io->io_Error);
                failed++;
            }
            reads++;
        }
    }
    ok = !failed;
release:
    while (n)
    {
        --n;
        FreeMem(held[n].block, held[n].size);
    }
close:
    CloseDevice((struct IORequest *)io);
done:
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("SHORT WINDOW TEST: %lu reads, %lu failures, %s\n", reads, failed, ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
