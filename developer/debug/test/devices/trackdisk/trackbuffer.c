/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on a 1 MiB Amiga with a writable scratch ADF made by make_adf.py
    in drive 0. This test writes one sector and formats two tracks.
*/

#include <aros/debug.h>
#include <devices/trackdisk.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#define SECTOR_SIZE 512
#define WRITTEN_SECTOR 66
#define NEIGHBOR_SECTOR 67
#define OTHER_TRACK_SECTOR 77
#define SPAN_FIRST_SECTOR 76
#define SPAN_SECTORS 12
#define FORMAT_FIRST_SECTOR 88
#define FORMAT_SECTORS 22

static UBYTE data[SECTOR_SIZE];
static int failures;

static BOOL check(BOOL okay, const char *what)
{
    if (!okay)
    {
        bug("TRACK BUFFER FAIL: %s\n", what);
        failures++;
    }
    return okay;
}

static BOOL io_command(struct IOStdReq *io, UWORD command)
{
    io->io_Command = command;
    return DoIO((struct IORequest *)io) == 0;
}

static BOOL transfer(struct IOStdReq *io, UWORD command, ULONG sector)
{
    io->io_Data = data;
    io->io_Length = sizeof(data);
    io->io_Offset = sector * sizeof(data);
    return io_command(io, command) && io->io_Actual == sizeof(data);
}

static UBYTE expected(ULONG sector, ULONG offset)
{
    return (sector * 39 + offset * 17 + (offset >> 3)) & 255;
}

static BOOL verify(struct IOStdReq *io, ULONG sector, UBYTE mask)
{
    ULONG i;

    if (!transfer(io, CMD_READ, sector))
        return FALSE;
    for (i = 0; i < sizeof(data); ++i)
        if (data[i] != (expected(sector, i) ^ mask))
            return FALSE;

    return TRUE;
}

static void format_tracks(struct IOStdReq *io)
{
    ULONG bytes = FORMAT_SECTORS * SECTOR_SIZE;
    UBYTE *tracks;
    ULONG sector, offset;

    if (!check(verify(io, FORMAT_FIRST_SECTOR, 0) &&
               verify(io, FORMAT_FIRST_SECTOR + FORMAT_SECTORS - 1, 0),
               "verify both scratch tracks before formatting"))
        return;

    tracks = AllocMem(bytes, MEMF_ANY);
    if (!check(tracks != NULL, "allocate test format data"))
        return;

    for (sector = 0; sector < FORMAT_SECTORS; sector++)
        for (offset = 0; offset < SECTOR_SIZE; offset++)
            tracks[sector * SECTOR_SIZE + offset] =
                expected(FORMAT_FIRST_SECTOR + sector, offset) ^ 0x55;
    io->io_Data = tracks;
    io->io_Offset = FORMAT_FIRST_SECTOR * SECTOR_SIZE;
    io->io_Length = bytes;
    check(io_command(io, TD_FORMAT) && io->io_Actual == bytes,
          "format two scratch tracks in one request");
    FreeMem(tracks, bytes);

    check(verify(io, FORMAT_FIRST_SECTOR, 0x55) &&
          verify(io, FORMAT_FIRST_SECTOR + FORMAT_SECTORS - 1, 0x55),
          "formatted data survives readback from both tracks");
}

/* Leave no Chip RAM block larger than limit. Shrinking only the largest
 * block is not enough: a 1 MiB Chip machine has other large blocks. */
#define MAX_RESERVED 32

struct reservation
{
    APTR block[MAX_RESERVED];
    ULONG size[MAX_RESERVED];
    ULONG count;
};

static void limit_chip(struct reservation *r, ULONG limit)
{
    ULONG largest;

    r->count = 0;
    while (r->count < MAX_RESERVED &&
           (largest = AvailMem(MEMF_CHIP | MEMF_LARGEST)) > limit)
    {
        r->size[r->count] = largest - limit;
        r->block[r->count] = AllocMem(r->size[r->count], MEMF_CHIP);
        if (!r->block[r->count])
            break;
        r->count++;
    }
}

static void release_chip(struct reservation *r)
{
    while (r->count > 0)
    {
        r->count--;
        FreeMem(r->block[r->count], r->size[r->count]);
    }
}

static BOOL verify_span(struct IOStdReq *io, UBYTE *buffer)
{
    ULONG sector, offset;

    io->io_Data = buffer;
    io->io_Offset = SPAN_FIRST_SECTOR * SECTOR_SIZE;
    io->io_Length = SPAN_SECTORS * SECTOR_SIZE;
    if (!io_command(io, CMD_READ) || io->io_Actual != io->io_Length)
        return FALSE;

    for (sector = 0; sector < SPAN_SECTORS; sector++)
        for (offset = 0; offset < SECTOR_SIZE; offset++)
            if (buffer[sector * SECTOR_SIZE + offset] != expected(SPAN_FIRST_SECTOR + sector, offset))
                return FALSE;

    return TRUE;
}

static void check_low_chip_memory(struct IOStdReq *io, ULONG workspace)
{
    ULONG span_bytes = SPAN_SECTORS * SECTOR_SIZE;
    UBYTE *span = AllocMem(span_bytes, MEMF_ANY);
    struct reservation reserved;

    limit_chip(&reserved, workspace);
    if (check(span && reserved.count && AvailMem(MEMF_CHIP | MEMF_LARGEST) == workspace,
              "limit contiguous Chip RAM for reads"))
    {
        ULONG clean = AvailMem(MEMF_CHIP);
        BOOL cached = verify(io, NEIGHBOR_SECTOR, 0);
        BOOL read = verify_span(io, span);

        bug("TRACK BUFFER LOW CHIP: %lu-byte workspace, cached %ld, two-track read %ld, I/O error %ld\n",
            workspace, (LONG)cached, (LONG)read, (LONG)io->io_Error);
        check(cached, "cache hit succeeds under Chip RAM pressure");
        check(read, "read across two tracks with fragmented Chip RAM");
        /* Low-memory handlers may free more, such as expunged libraries. */
        check(AvailMem(MEMF_CHIP) >= clean, "short reads return their DMA workspace");

        check(verify(io, OTHER_TRACK_SECTOR, 0), "prime sector before rejected write");
        data[0] ^= 0xff;
        check(!transfer(io, CMD_WRITE, OTHER_TRACK_SECTOR) && io->io_Error == TDERR_NoMem &&
              io->io_Actual == 0, "write requires a full track workspace before accepting data");
        check(verify(io, OTHER_TRACK_SECTOR, 0), "rejected write preserves the cached sector");
    }

    release_chip(&reserved);
    if (span)
        FreeMem(span, span_bytes);
    check(io_command(io, CMD_CLEAR) && verify(io, OTHER_TRACK_SECTOR, 0),
          "sector remains unchanged on disk");
}

static void check_reserved_workspace(struct IOStdReq *io)
{
    struct reservation reserved;

    limit_chip(&reserved, 1024);
    if (check(reserved.count && AvailMem(MEMF_CHIP | MEMF_LARGEST) <= 1024,
              "leave only 1 KiB for uncached reads"))
    {
        check(verify(io, NEIGHBOR_SECTOR, 0), "serve the cached track without DMA space");
        check(verify(io, OTHER_TRACK_SECTOR, 0) && verify(io, NEIGHBOR_SECTOR, 0),
              "read uncached sectors on two tracks with only 1 KiB free");
    }
    release_chip(&reserved);
    check(verify(io, OTHER_TRACK_SECTOR, 0), "retry the read after releasing Chip RAM");
}

int main(void)
{
    struct MsgPort *port;
    struct IOStdReq *io = NULL;
    BOOL opened = FALSE;
    IPTR clean, dirty, flushed;
    ULONG attempt, i;

    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024)
    {
        bug("TRACK BUFFER SKIP: requires at most 1 MiB public RAM\n");
        return 5;
    }
    port = CreateMsgPort();
    if (port)
        io = (struct IOStdReq *)CreateIORequest(port, sizeof(struct IOExtTD));
    if (io)
        opened = OpenDevice("trackdisk.device", 0, (struct IORequest *)io, 0) == 0;
    if (!check(opened, "open drive 0"))
        goto cleanup;

    Forbid();
    struct Task *task = FindTask("trackdisk.device");
    ULONG stack = task ? (UBYTE *)task->tc_SPUpper - (UBYTE *)task->tc_SPLower : 0;
    Permit();
    check(stack && stack <= 2048, "floppy device fits a 2 KiB stack");

    for (attempt = 0; attempt < 60; ++attempt)
    {
        if (io_command(io, TD_CHANGESTATE) && io->io_Actual == 0)
            break;
        Delay(5);
    }
    if (!check(attempt < 60, "scratch disk became ready") ||
        !check(io_command(io, TD_PROTSTATUS) && io->io_Actual == 0,
               "scratch disk is writable") ||
        !check(verify(io, WRITTEN_SECTOR, 0), "verify the scratch sector before overwriting it") ||
        !check(verify(io, NEIGHBOR_SECTOR, 0), "prime the clean track"))
        goto cleanup;

    for (i = 0; i < sizeof(data); ++i)
        data[i] = expected(WRITTEN_SECTOR, i) ^ 0xff;

    clean = AvailMem(MEMF_CHIP);
    if (!check(transfer(io, CMD_WRITE, WRITTEN_SECTOR), "write a sector of the cached track"))
        goto cleanup;
    dirty = AvailMem(MEMF_CHIP);
    check(verify(io, NEIGHBOR_SECTOR, 0), "unflushed write preserves a clean sector");
    check(io_command(io, CMD_UPDATE), "flush the dirty track");
    flushed = AvailMem(MEMF_CHIP);
    bug("TRACK BUFFER CHIP RAM: clean %ld, dirty %ld, flushed %ld\n",
        (long)clean, (long)dirty, (long)flushed);
    check(dirty < clean && clean == flushed,
          "flushing returns the disk DMA workspace to Chip RAM");
    check(io_command(io, CMD_CLEAR), "invalidate the buffered track");
    check(verify(io, WRITTEN_SECTOR, 0xff), "the changed sector survives a disk read");
    check(verify(io, NEIGHBOR_SECTOR, 0), "the neighboring sector survives writeback");
    check(AvailMem(MEMF_CHIP) == clean, "a disk read returns the DMA workspace");
    format_tracks(io);
    check(AvailMem(MEMF_CHIP) == clean, "formatting returns the DMA workspace");
    if (check(verify(io, NEIGHBOR_SECTOR, 0), "prime the track for the memory pressure test"))
        check_low_chip_memory(io, 6144);
    if (check(verify(io, NEIGHBOR_SECTOR, 0), "prime the track again under tighter pressure"))
        check_low_chip_memory(io, 1536);
    if (check(verify(io, NEIGHBOR_SECTOR, 0), "prime the track before exhausting the workspace"))
        check_reserved_workspace(io);

cleanup:
    if (opened)
        CloseDevice((struct IORequest *)io);
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    bug("TRACK BUFFER TEST: %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
