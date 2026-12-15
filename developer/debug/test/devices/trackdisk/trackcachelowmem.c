/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* The track cache must give its memory back to an allocation that does
 * not fit otherwise. Without Fast RAM the cache sits at the top of Chip
 * RAM, next to the largest free block, so an allocation a little larger
 * than that block needs it. Run with more than 1 MiB of Chip RAM and no
 * Fast RAM, from another device with the floppy drive empty, and insert
 * the disk from make_adf.py once this program is loaded. */
#include <aros/debug.h>
#include <devices/trackdisk.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>

#define SECTOR_SIZE 512
/* Well below the four 11-sector slots the cache holds. */
#define SLACK 4096

static UBYTE contents(ULONG sector, ULONG offset)
{
    return (sector * 39 + offset * 17 + (offset >> 3)) & 255;
}

static ULONG read_sector(struct IOExtTD *request, UBYTE *buffer, ULONG sector)
{
    struct IOStdReq *io = &request->iotd_Req;
    ULONG offset;

    io->io_Command = CMD_READ;
    io->io_Data = buffer;
    io->io_Length = SECTOR_SIZE;
    io->io_Offset = sector * SECTOR_SIZE;
    if (DoIO((struct IORequest *)request) || io->io_Actual != SECTOR_SIZE)
    {
        bug("TRACK CACHE LOWMEM FAIL: sector %lu error %ld, actual %lu\n",
            sector, (LONG)io->io_Error, io->io_Actual);
        return 1;
    }
    for (offset = 0; offset < SECTOR_SIZE; ++offset)
    {
        if (buffer[offset] != contents(sector, offset))
        {
            bug("TRACK CACHE LOWMEM FAIL: sector %lu byte %lu\n", sector, offset);
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    static const ULONG sectors[] = {0, 11, 22, 0};
    struct MsgPort *port = NULL;
    struct IOExtTD *request = NULL;
    struct IOStdReq *io;
    UBYTE *buffer = NULL;
    APTR block;
    IPTR largest = 0;
    ULONG attempt, failures = 0;
    BOOL opened = FALSE;

    if (AvailMem(MEMF_FAST | MEMF_TOTAL) != 0 ||
        AvailMem(MEMF_CHIP | MEMF_TOTAL) <= 1024 * 1024)
    {
        bug("TRACK CACHE LOWMEM SKIP: requires more than 1 MiB Chip RAM"
            " and no Fast RAM\n");
        return 5;
    }

    port = CreateMsgPort();
    if (port)
        request = (APTR)CreateIORequest(port, sizeof(*request));
    buffer = AllocMem(SECTOR_SIZE, MEMF_PUBLIC);
    if (!request || !buffer ||
        OpenDevice("trackdisk.device", 0, (struct IORequest *)request, 0))
    {
        bug("TRACK CACHE LOWMEM FAIL: could not open drive 0 or allocate I/O\n");
        failures++;
        goto cleanup;
    }
    opened = TRUE;
    io = &request->iotd_Req;

    /* trackdisk polls for insertion, so the first change-state request
     * can still report an empty drive just after the disk is inserted. */
    for (attempt = 0; attempt < 60; ++attempt)
    {
        io->io_Command = TD_CHANGESTATE;
        if (!DoIO((struct IORequest *)request) && !io->io_Actual)
            break;
        Delay(5);
    }
    if (attempt == 60)
    {
        bug("TRACK CACHE LOWMEM FAIL: fixture disk did not become ready\n");
        failures++;
        goto cleanup;
    }

    /* A read by a process fills the cache. */
    failures += read_sector(request, buffer, 0);
    failures += read_sector(request, buffer, 11);

    largest = AvailMem(MEMF_CHIP | MEMF_LARGEST);
    block = AllocMem(largest + SLACK, MEMF_CHIP);
    if (block)
        FreeMem(block, largest + SLACK);
    else
    {
        bug("TRACK CACHE LOWMEM FAIL: no %lu bytes of Chip RAM\n",
            (ULONG)(largest + SLACK));
        failures++;
    }

    /* Reads still work once the cache has been given back. */
    for (attempt = 0; attempt < sizeof(sectors) / sizeof(*sectors); ++attempt)
        failures += read_sector(request, buffer, sectors[attempt]);

cleanup:
    if (opened)
        CloseDevice((struct IORequest *)request);
    if (buffer)
        FreeMem(buffer, SECTOR_SIZE);
    if (request)
        DeleteIORequest((APTR)request);
    if (port)
        DeleteMsgPort(port);
    bug("TRACK CACHE LOWMEM: largest %lu\n", (ULONG)largest);
    bug("TRACK CACHE LOWMEM TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
