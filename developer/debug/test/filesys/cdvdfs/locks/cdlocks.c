/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on a CDVDFS volume mounted at CD0: with S/Startup-Sequence.
    Send the duplicate packet directly so DOS never reads a freed lock.
*/

#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>

static ULONG failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    if (!okay)
    {
        bug("CDLOCKS FAIL: %s\n", what);
        failures++;
    }
}

int main(void)
{
    BPTR lock = Lock("CD0:S", ACCESS_READ);
    BPTR copy, parent;
    struct MsgPort *handler;
    struct FileInfoBlock fib;
    LONG result, error;

    if (!lock)
    {
        bug("CDLOCKS FAIL: cannot lock CD0:S\n");
        return RETURN_FAIL;
    }

    handler = ((struct FileLock *)BADDR(lock))->fl_Task;
    copy = DupLock(lock);
    check(copy != BNULL, "duplicate directory lock");
    parent = ParentDir(lock);
    check(parent != BNULL, "obtain parent lock");
    if (parent)
        UnLock(parent);

    check(UnLock(lock), "release directory lock");
    result = DoPkt(handler, ACTION_FREE_LOCK, lock, 0, 0, 0, 0);
    error = IoErr();
    check(result == DOSFALSE && error == ERROR_INVALID_LOCK,
          "reject repeated free with ERROR_INVALID_LOCK");

    check(DoPkt(handler, ACTION_FREE_LOCK, 0, 0, 0, 0, 0) == DOSTRUE,
          "null lock remains a no-op");
    if (copy)
    {
        check(Examine(copy, &fib) && fib.fib_DirEntryType > 0,
              "independent lock still identifies a directory");
        check(UnLock(copy), "release independent lock");
    }
    lock = Lock("CD0:S/Startup-Sequence", ACCESS_READ);
    check(lock != BNULL, "handler still serves file locks");
    if (lock)
    {
        BPTR file = OpenFromLock(lock);
        check(file != BNULL, "convert a live lock to a file handle");
        if (file)
        {
            struct FileHandle *fh = BADDR(file);
            UBYTE byte;

            result = DoPkt(handler, ACTION_FREE_LOCK, lock, 0, 0, 0, 0);
            error = IoErr();
            check(result == DOSFALSE && error == ERROR_INVALID_LOCK,
                  "conversion consumed the original lock");
            check(DoPkt(handler, ACTION_CURRENT_VOLUME, fh->fh_Arg1, 0, 0, 0, 0) != 0,
                  "converted handle belongs to the mounted volume");
            check(Read(file, &byte, 1) == 1, "converted handle remains readable");
            check(Close(file), "close converted handle");
        }
        else
            UnLock(lock);
    }

    bug("CDLOCKS TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
