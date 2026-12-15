/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Start from another device with the floppy drive empty. Insert the
 * read-only disk from make_adf.py once this program is loaded. */
#include <aros/debug.h>
#include <devices/trackdisk.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define SECTOR_SIZE 512
#define GUARD_SIZE 16
#define ALLOCATION_SIZE (SECTOR_SIZE + 2 * GUARD_SIZE)

static UBYTE contents(ULONG sector, ULONG offset)
{
    return (sector * 39 + offset * 17 + (offset >> 3)) & 255;
}

int main(void)
{
    static const ULONG sectors[] = {0, 11, 46, 144, 0, 12, 46, 144};
    struct MsgPort *port = NULL;
    struct IOExtTD *request = NULL;
    struct IOStdReq *io;
    UBYTE *allocation = NULL;
    IPTR before, after;
    ULONG attempt, failures = 0;
    BOOL opened = FALSE;

    if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024)
    {
        bug("TRACK CACHE SKIP: requires at most 1 MiB public RAM\n");
        return 5;
    }

    port = CreateMsgPort();
    if (port)
        request = (APTR)CreateIORequest(port, sizeof(*request));
    allocation = AllocMem(ALLOCATION_SIZE, MEMF_CHIP);
    if (!request || !allocation ||
        OpenDevice("trackdisk.device", 0, (struct IORequest *)request, 0))
    {
        bug("TRACK CACHE FAIL: could not open drive 0 or allocate I/O\n");
        failures++;
        goto cleanup;
    }
    opened = TRUE;
    io = &request->iotd_Req;
    before = AvailMem(MEMF_PUBLIC);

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
        bug("TRACK CACHE FAIL: fixture disk did not become ready\n");
        failures++;
        goto cleanup;
    }

    for (attempt = 0; attempt < sizeof(sectors) / sizeof(*sectors); ++attempt)
    {
        ULONG offset, sector = sectors[attempt];

        memset(allocation, 0xa5, ALLOCATION_SIZE);
        io->io_Command = CMD_READ;
        io->io_Data = allocation + GUARD_SIZE;
        io->io_Length = SECTOR_SIZE;
        io->io_Offset = sector * SECTOR_SIZE;
        if (DoIO((struct IORequest *)request) || io->io_Actual != SECTOR_SIZE)
        {
            bug("TRACK CACHE FAIL: sector %lu error %ld, actual %lu\n",
                sector, (LONG)io->io_Error, io->io_Actual);
            failures++;
            continue;
        }
        for (offset = 0; offset < ALLOCATION_SIZE; ++offset)
        {
            UBYTE expect = 0xa5;
            if (offset >= GUARD_SIZE && offset < GUARD_SIZE + SECTOR_SIZE)
                expect = contents(sector, offset - GUARD_SIZE);
            if (allocation[offset] != expect)
            {
                bug("TRACK CACHE FAIL: sector %lu byte %lu\n", sector, offset);
                failures++;
                break;
            }
        }
    }
    after = AvailMem(MEMF_PUBLIC);
    if (after + 8192 < before)
        failures++;
    bug("TRACK CACHE MEMORY: before %lu after %lu\n", (ULONG)before, (ULONG)after);

cleanup:
    if (opened)
        CloseDevice((struct IORequest *)request);
    if (allocation)
        FreeMem(allocation, ALLOCATION_SIZE);
    if (request)
        DeleteIORequest((APTR)request);
    if (port)
        DeleteMsgPort(port);
    bug("TRACK CACHE TEST: %lu failures\n", failures);
    return failures ? 20 : 0;
}
