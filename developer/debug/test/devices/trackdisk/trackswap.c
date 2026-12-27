/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Boot an OFS DD disk named SwapOne with this program in S:Startup-Sequence.
 * Use >1 MiB RAM so decoded tracks can be cached. When prompted on serial,
 * insert an OFS DD disk named SwapTwo in DF0 within 8 seconds.
 * Neither disk is written. */
#include <aros/debug.h>
#include <devices/trackdisk.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static BOOL readSector(struct IOStdReq *io, UBYTE *data, ULONG sector)
{
    io->io_Command = CMD_READ;
    io->io_Data = data;
    io->io_Offset = sector * 512;
    io->io_Length = 512;
    return !DoIO((struct IORequest *)io) && io->io_Actual == 512;
}

static BOOL mounted(void)
{
    struct DosList *dl = LockDosList(LDF_READ | LDF_VOLUMES);
    BOOL online;

    dl = FindDosEntry(dl, "SwapTwo", LDF_VOLUMES);
    online = dl && dl->dol_Task;
    UnLockDosList(LDF_READ | LDF_VOLUMES);
    return online;
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct IOStdReq *io = port ? (APTR)CreateIORequest(port, sizeof(struct IOExtTD)) : NULL;
    UBYTE *data = AllocMem(512, MEMF_CHIP);
    BPTR lock = Lock("DF0:", SHARED_LOCK);
    ULONG attempt, counter;
    BOOL opened = FALSE, fresh, published;
    int result = RETURN_FAIL;

    if (!lock || !io || !data ||
        OpenDevice("trackdisk.device", 0, (struct IORequest *)io, 0))
        goto done;
    opened = TRUE;

    /* Prime the root track, then displace it from the single-track buffer. */
    if (!readSector(io, data, 880) || memcmp(data + 432, "\007SwapOne", 8) ||
        !readSector(io, data, 891))
        goto done;

    io->io_Command = TD_CHANGENUM;
    if (DoIO((struct IORequest *)io))
        goto done;
    counter = io->io_Actual;
    /* A reader may be examining the volume list when the new disk arrives.
     * After it releases the lock, publication must not require a DOS packet. */
    LockDosList(LDF_READ | LDF_VOLUMES);
    bug("TRACK SWAP: insert SwapTwo in DF0 within 8 seconds\n");
    Delay(15 * 50);
    UnLockDosList(LDF_READ | LDF_VOLUMES);

    if (DoIO((struct IORequest *)io) || io->io_Actual == counter)
    {
        bug("TRACK SWAP: no complete disk change detected\n");
        goto done;
    }
    for (attempt = 0; attempt < 50 && !mounted(); attempt++)
        Delay(5);
    published = attempt < 50;
    fresh = readSector(io, data, 880) && !memcmp(data + 432, "\007SwapTwo", 8);
    bug("TRACK SWAP: new root %ld, new volume %ld\n", (LONG)fresh, (LONG)published);
    if (fresh && published)
        result = RETURN_OK;

done:
    if (opened)
        CloseDevice((struct IORequest *)io);
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    if (data)
        FreeMem(data, 512);
    if (lock)
        UnLock(lock);
    bug("TRACK SWAP: %s\n", result == RETURN_OK ? "PASS" : "FAIL");
    return result;
}
