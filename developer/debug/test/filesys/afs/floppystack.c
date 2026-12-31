/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Boot a writable scratch OFS or FFS disk in DF0. Exercise file extension
 * blocks, directory changes and missing files on the actual boot handler.
 * On a protected copy run "floppystack PROTECTED" and click Cancel. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static UBYTE block[1021];
static ULONG failures;

static BOOL check(BOOL ok, CONST_STRPTR what)
{
    if (!ok)
    {
        bug("FLOPPY STACK FAIL: %s (IoErr %ld)\n", what, IoErr());
        ++failures;
    }
    return ok;
}

static void check_locks(BPTR dir, CONST_STRPTR path)
{
    BPTR copies[32];
    ULONG i;
    /* Finish the directory write before measuring. A delayed flush can
     * otherwise return the DMA workspace in the middle of the batch. */
    struct MsgPort *port = ((struct FileLock *)BADDR(dir))->fl_Task;
    if (!check(DoPkt(port, ACTION_FLUSH, 0, 0, 0, 0, 0), "flush the test directory"))
        return;
    IPTR before = AvailMem(MEMF_ANY);
    for (i = 0; i < 32; ++i)
    {
        copies[i] = DupLock(dir);
        if (!check(copies[i] != BNULL, "duplicate directory lock"))
            break;
    }
    IPTR used = before - AvailMem(MEMF_ANY);
    check(used <= i * 64, "directory locks fit 64 bytes each");
    while (i)
        UnLock(copies[--i]);
    check(AvailMem(MEMF_ANY) == before, "all duplicated locks released");

    before = AvailMem(MEMF_ANY);
    for (i = 0; i < 32; ++i)
    {
        BPTR duplicate = CreateDir(path);
        BOOL rejected = !duplicate && IoErr() == ERROR_OBJECT_EXISTS;
        if (duplicate)
            UnLock(duplicate);
        if (!check(rejected, "reject creating the same directory twice"))
            break;
    }
    IPTR lost = before - AvailMem(MEMF_ANY);
    bug("FLOPPY STACK: lock batch %ld bytes, failed creates lost %ld bytes\n",
        (LONG)used, (LONG)lost);
    check(lost == 0, "failed directory creation releases the lock");
}

static int protected_disk(void)
{
    struct InfoData info __attribute__((aligned(4)));
    BPTR lock = Lock("DF0:", ACCESS_READ);
    BOOL protected = lock && Info(lock, &info) && info.id_DiskState == ID_WRITE_PROTECTED;
    if (lock) UnLock(lock);
    if (!check(protected, "expected a write-protected disk"))
        return RETURN_FAIL;

    PutStr("Cancel the floppy write protection requester.\n");
    Flush(Output());
    lock = CreateDir("DF0:__afs_stack_test");
    check(!lock && IoErr() == ERROR_DISK_WRITE_PROTECTED, "cancel a protected write");
    if (lock) UnLock(lock);
    lock = Lock("DF0:S/Startup-Sequence", ACCESS_READ);
    check(lock != BNULL, "read the boot disk after cancellation");
    if (lock) UnLock(lock);
    bug("FLOPPY PROTECTED TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}

int main(int argc, char **argv)
{
    static const char path[] = "DF0:__afs_stack_test";
    struct FileInfoBlock fib __attribute__((aligned(4)));
    BPTR dir, old, file;
    ULONG i, j, stack;
    struct Task *handler;

    if (argc == 2 && !strcmp(argv[1], "PROTECTED"))
        return protected_disk();
    dir = CreateDir(path);
    if (!check(dir != BNULL, "create a new scratch directory"))
        return RETURN_FAIL;
    check_locks(dir, path);
    old = CurrentDir(dir);
    struct MsgPort *port = ((struct FileLock *)BADDR(dir))->fl_Task;
    handler = port && port->mp_Flags == PA_SIGNAL ? port->mp_SigTask : NULL;
    stack = handler ? (UBYTE *)handler->tc_SPUpper - (UBYTE *)handler->tc_SPLower : 0;
    check(stack && stack <= 4608, "boot floppy handler fits 4.5 KiB");

    file = Open("data", MODE_NEWFILE);
    if (!check(file != BNULL, "create file"))
        goto done;
    for (i = 0; i < 48; ++i)
    {
        for (j = 0; j < sizeof(block); ++j)
            block[j] = (UBYTE)(i * 13 + j);
        if (!check(Write(file, block, sizeof(block)) == sizeof(block), "write data"))
            break;
    }
    check(Close(file), "close file");
    if (!check(Rename("data", "renamed"), "rename file"))
        goto done;
    check(Examine(dir, &fib) && ExNext(dir, &fib) &&
          !strcmp(fib.fib_FileName, "renamed") && fib.fib_Size == 48 * sizeof(block),
          "enumerate the renamed file and its size");
    file = Open("data", MODE_OLDFILE);
    check(!file && IoErr() == ERROR_OBJECT_NOT_FOUND, "old name is absent");
    if (file)
        Close(file);
    file = Open("renamed", MODE_OLDFILE);
    if (check(file != BNULL, "reopen file"))
    {
        for (i = 0; i < 48; ++i)
        {
            ULONG n = (i * 17) % 48;
            if (!check(Seek(file, n * sizeof(block), OFFSET_BEGINNING) != -1 &&
                       Read(file, block, sizeof(block)) == sizeof(block), "seek and read"))
                break;
            for (j = 0; j < sizeof(block); ++j)
                if (block[j] != (UBYTE)(n * 13 + j))
                    break;
            if (!check(j == sizeof(block), "data survives random access"))
                break;
        }
        Close(file);
    }
done:
    DeleteFile("data");
    DeleteFile("renamed");
    CurrentDir(old);
    UnLock(dir);
    check(DeleteFile(path), "remove scratch directory");
    bug("FLOPPY STACK TEST: %lu bytes, %lu failures\n", stack, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
