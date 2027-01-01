/* Copyright (C) 2027, The AROS Development Team. All rights reserved. */

/* Run on a fresh RAM: disk. Keep the directory locks live while measuring
 * so that neither closed handles nor idle cleanup can hide their cost. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/exall.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define ROOT "RAM:ramstorage-test"
#define FILE_NAME ROOT "/data"
#define ALIAS ROOT "/alias"
#define COUNT 32

static ULONG failures;
static struct InfoData info;
static UBYTE data[1024];
static ULONG scan_buffer[24];

static BOOL check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("RAM STORAGE FAIL: %s (IoErr %ld)\n", what, IoErr());
        failures++;
    }
    return ok;
}

static void name(char *path, ULONG index)
{
    char *end = path + sizeof(ROOT "/d") - 1;
    end[0] = '0' + index / 10;
    end[1] = '0' + index % 10;
}

static void directories(BPTR root)
{
    BPTR locks[COUNT];
    char path[] = ROOT "/d00";
    ULONG count = 0, entries = 0;
    struct ExAllControl *scan;
    ULONG before = AvailMem(MEMF_PUBLIC);

    for (; count < COUNT; count++)
    {
        name(path, count);
        locks[count] = CreateDir(path);
        if (!check(locks[count] != BNULL, "create directory"))
            break;
    }
    LONG used = (LONG)(before - AvailMem(MEMF_PUBLIC));
    bug("RAM STORAGE: %lu locked directories use %ld bytes\n", count, used);
    /* Budget 6 KiB for 32 live directories including their names and locks. */
    check(used <= 6 * 1024, "directory and lock footprint");
    for (ULONG i = 0; i < count; i++)
        UnLock(locks[i]);

    scan = AllocDosObject(DOS_EXALLCONTROL, NULL);
    if (check(scan != NULL, "allocate scan"))
    {
        struct ExAllData *buffer = (struct ExAllData *)scan_buffer;
        BOOL more;
        do
        {
            more = ExAll(root, buffer, sizeof(scan_buffer), ED_TYPE, scan);
            entries += scan->eac_Entries;
        } while (more && scan->eac_Entries && entries <= count);
        check(!more && IoErr() == ERROR_NO_MORE_ENTRIES && entries == count,
              "enumerate small batches");
        FreeDosObject(DOS_EXALLCONTROL, scan);
    }
    for (ULONG parity = 0; parity < 2; parity++)
        for (ULONG i = parity; i < count; i += 2)
        {
            name(path, i);
            check(DeleteFile(path), "delete directory");
        }
}

/* Release and reuse the first handle while a second cursor is still live. */
static void cursors(void)
{
    BPTR a = Open(FILE_NAME, MODE_OLDFILE);
    BPTR b = Open(FILE_NAME, MODE_OLDFILE);
    UBYTE byte;
    if (check(a != BNULL && b != BNULL, "open two readers"))
    {
        check(Seek(a, 1026, OFFSET_BEGINNING) == 0, "first cursor");
        check(Seek(b, 23, OFFSET_BEGINNING) == 0, "independent second cursor");
        check(Close(a), "close first reader");
        a = Open(FILE_NAME, MODE_OLDFILE);
        if (check(a != BNULL, "reopen first reader"))
        {
            check(Read(a, &byte, 1) == 1 && byte == 19, "reset reused cursor");
            check(Read(b, &byte, 1) == 1 && byte == (UBYTE)(23 * 13 + 19),
                  "preserve second cursor");
        }
    }
    if (b)
        Close(b);
    if (a)
        Close(a);
}

static void file_data(void)
{
    BPTR file = Open(FILE_NAME, MODE_NEWFILE);
    if (!check(file != BNULL, "create file"))
        return;

    for (ULONG i = 0; i < sizeof(data); ++i)
        data[i] = (UBYTE)(i * 13 + 19);
    for (ULONG n = 0; n < 36; n++)
        if (!check(Write(file, data, sizeof(data)) == sizeof(data), "extend file"))
            break;
    check(Seek(file, 0, OFFSET_BEGINNING) != -1, "seek to start");
    check(SetFileSize(file, 1031, OFFSET_BEGINNING) == 1031, "truncate within block");
    check(Close(file), "close");
    cursors();
    check(SetComment(FILE_NAME, "temporary comment"), "add comment");
    check(SetComment(FILE_NAME, ""), "remove comment");

    BPTR lock = Lock(FILE_NAME, SHARED_LOCK);
    if (check(lock != BNULL, "lock file"))
    {
        check(MakeLink(ALIAS, (SIPTR)lock, LINK_HARD), "create hard link");
        UnLock(lock);
    }
    check(DeleteFile(FILE_NAME), "delete original");
    file = Open(ALIAS, MODE_OLDFILE);
    if (check(file != BNULL, "open surviving alias"))
    {
        check(Seek(file, 1019, OFFSET_BEGINNING) != -1, "seek across blocks");
        memset(data, 0, sizeof(data));
        check(Read(file, data, sizeof(data)) == 12, "exact end of file");
        for (ULONG i = 0; i < 12; i++)
            check(data[i] == (UBYTE)((1019 + i) * 13 + 19), "preserve contents");
        Close(file);
    }
    check(DeleteFile(ALIAS), "delete last link");
}

int main(void)
{
    BPTR dir = CreateDir(ROOT);
    if (!check(dir != BNULL, "create test root"))
        return RETURN_FAIL;
    if (check(Info(dir, &info), "get initial block count"))
    {
        LONG initial = info.id_NumBlocksUsed;
        ULONG before = AvailMem(MEMF_PUBLIC);
        directories(dir);
        file_data();
        check(Info(dir, &info) && info.id_NumBlocksUsed == initial,
              "restore block count after deletion");
        check(AvailMem(MEMF_PUBLIC) + 256 >= before, "release file and directory storage");
    }
    UnLock(dir);
    check(DeleteFile(ROOT), "remove test root");
    bug("RAM STORAGE TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
