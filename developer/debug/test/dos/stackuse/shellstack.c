/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run from a fresh Shell with RAM: and T: available. Each script gets its
 * own child CLI, aliases, and command path. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

static BOOL run(CONST_STRPTR path, CONST_STRPTR script, CONST_STRPTR expected)
{
    char buf[512];
    BPTR file = Open(path, MODE_NEWFILE), input;
    LONG rc, n;
    BOOL ok;

    if (!file)
        return FALSE;
    /* A SYSTEM shell reads only one command from its standard input.
     * The child closes its separate script stream on completion. */
    input = Open("NIL:", MODE_OLDFILE);
    if (!input)
    {
        Close(file);
        DeleteFile(path);
        return FALSE;
    }
    rc = SystemTags(script, SYS_ScriptInput, input, SYS_Output, file, TAG_DONE);
    Close(file);
    file = Open(path, MODE_OLDFILE);
    if (!file)
        return FALSE;
    n = Read(file, buf, sizeof(buf));
    Close(file);
    DeleteFile(path);
    ok = rc == RETURN_OK && n == (LONG)strlen(expected) &&
         !memcmp(buf, expected, n);
    if (!ok)
        bug("SHELL STACK FAIL: %s rc %ld bytes %ld\n", script, rc, n);
    return ok;
}

int main(int argc, char **argv)
{
    struct Process *self = (struct Process *)FindTask(NULL);
    char dir[80], path[96], name[128], expected[384];
    static char chain[2048];
    BPTR lock;
    BOOL ok;
    unsigned i;
    char *p = chain;

    for (i = 0; i < 100; ++i)
    {
        snprintf(dir, sizeof(dir), "RAM:stack-%lu-%u", (ULONG)self->pr_TaskNum, i);
        lock = CreateDir(dir);
        if (lock || IoErr() != ERROR_OBJECT_EXISTS)
            break;
    }
    if (!lock)
    {
        bug("SHELL STACK: CreateDir failed %ld\n", IoErr());
        return RETURN_FAIL;
    }
    UnLock(lock);
    /* NameFromLock needs to duplicate a shared lock. */
    lock = Lock(dir, SHARED_LOCK);
    ok = lock && NameFromLock(lock, name, sizeof(name));
    if (lock)
        UnLock(lock);
    if (!ok)
    {
        bug("SHELL STACK: cannot resolve %s\n", dir);
        DeleteFile(dir);
        return RETURN_FAIL;
    }
    snprintf(path, sizeof(path), "%s/out", dir);
    snprintf(expected, sizeof(expected), "Current Directory\n%s\nC:\n", name);
    snprintf(chain, sizeof(chain), "Path RESET\nPath %s ADD SHOW\n", dir);
    ok = run(path, chain, expected);
    ok &= run(path, "Path RESET\nPath\n", "Current Directory\nC:\n");
    ok &= run(path, "Alias AStack Echo before [] after\nAStack middle\n",
              "before middle after\n");
    ok &= run(path, "Alias Echo invalid\n\"Echo\" quoted\n", "quoted\n");
    /* A conversion fault is printed to Output(), while the script keeps
     * the previous command's successful return code. */
    Fault(ERROR_LINE_TOO_LONG, NULL, expected, 80);
    strcat(expected, "\n");
    ok &= run(path, "Alias AStack BStack\nAlias BStack AStack\nAStack\n", expected);
    ok &= run(path, "Echo `Echo embedded`\n", "embedded\n");
    /* SHORT lets older ROMs run the semantic controls without overflowing
     * their Shell task on the long chain. */
    if (argc == 1 || strcmp(argv[1], "SHORT"))
    {
        for (i = 0; i < 40; ++i)
            p += sprintf(p, "Alias Stack%u Stack%u\n", i, i + 1);
        /* A long line immediately afterwards also checks the Shell's
         * reusable input buffer after an odd number of expansions. */
        strcpy(p, "Alias Stack40 Echo\nStack0 survived\n");
        p += strlen(p);
        /* Keep the argument itself within ReadArgs' 256-byte limit. */
        memset(p, ' ', 160);
        p += 160;
        strcpy(p, "Echo ");
        p += 5;
        memset(p, 'w', 220);
        strcpy(p + 220, "\n");
        strcpy(expected, "survived\n");
        strcat(expected, p);
        ok &= run(path, chain, expected);
    }
    ok &= run(path, "Echo recovered\n", "recovered\n");
    ok &= DeleteFile(dir) != 0;
    bug("SHELL STACK TEST: %s\n", ok ? "pass" : "fail");
    return ok ? RETURN_OK : RETURN_FAIL;
}
