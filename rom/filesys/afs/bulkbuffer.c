/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
*/

#include "os.h"
#include "cache.h"
#include "afsblocks.h"

#define BULK_MAX_BYTES 65536

BOOL initBulkBuffer(struct AFSBase *afsbase, struct Volume *volume)
{
ULONG blocks;

#ifdef AFS_MAX_RAM_WITHOUT_BULK_BUFFER
        /* The caller can use the regular block cache if bulk I/O is disabled. */
        if (AvailMem(MEMF_PUBLIC | MEMF_TOTAL) <= AFS_MAX_RAM_WITHOUT_BULK_BUFFER)
                return FALSE;
#endif
        blocks = BULK_MAX_BYTES / BLOCK_SIZE(volume);
        if (blocks > (ULONG)volume->numbuffers)
                blocks = volume->numbuffers;
        if (blocks < 2)
                blocks = 2;
        volume->bulkbuffer = AllocVec((IPTR)blocks * BLOCK_SIZE(volume), MEMF_PUBLIC);
        volume->bulkblocks = volume->bulkbuffer != NULL ? blocks : 0;
        return volume->bulkbuffer != NULL;
}

void freeBulkBuffer(struct AFSBase *afsbase, struct Volume *volume)
{
        FreeVec(volume->bulkbuffer);
        volume->bulkbuffer = NULL;
        volume->bulkblocks = 0;
}
