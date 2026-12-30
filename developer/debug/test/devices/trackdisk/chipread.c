/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run DF0:chipread first from Startup-Sequence on a 512 KiB Chip +
 * 512 KiB Slow A500. No Workbench, expansion boards or prior output.
 * The application must be able to reserve 505 KiB of contiguous Chip RAM
 * while reading from two different tracks of its own executable. */
#include <aros/debug.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static UBYTE first[512], last[512], buffer[512];

int main(void)
{
    const ULONG size = 505 * 1024;
    BPTR file = Open("DF0:chipread", MODE_OLDFILE);
    APTR block = NULL;
    BOOL ok = FALSE;

    if (!file)
        return RETURN_FAIL;
    if (Read(file, first, sizeof(first)) != sizeof(first) ||
        Seek(file, -(LONG)sizeof(last), OFFSET_END) == -1 ||
        Read(file, last, sizeof(last)) != sizeof(last) ||
        !memcmp(first, last, sizeof(first)))
        goto done;
    bug("CHIP READ: largest block %lu bytes\n", AvailMem(MEMF_CHIP | MEMF_LARGEST));
    block = AllocMem(size, MEMF_CHIP);
    if (!block)
        goto done;
    ok = Seek(file, 0, OFFSET_BEGINNING) >= 11 * 512 &&
         Read(file, buffer, sizeof(buffer)) == sizeof(buffer) &&
         !memcmp(first, buffer, sizeof(first)) &&
         Seek(file, -(LONG)sizeof(last), OFFSET_END) != -1 &&
         Read(file, buffer, sizeof(buffer)) == sizeof(buffer) &&
         !memcmp(last, buffer, sizeof(last));
done:
    if (block)
        FreeMem(block, size);
    Close(file);
    bug("CHIP READ TEST: reserve %lu bytes and reread, %s\n",
        size, ok ? "pass" : "FAIL");
    return ok ? RETURN_OK : RETURN_FAIL;
}
