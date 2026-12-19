/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Check what reaches a command through the actual shell. Echo accepts
 * literal arguments and needs no monitor files or external List command. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    static const struct
    {
        const char *args;
        const char *expected;
    } cases[] = {
        { "DEVS:Monitors/~(#?.info|VGAOnly)", "DEVS:Monitors/~(#?.info|VGAOnly)\n" },
        { "dir/(a|(b|c)).txt", "dir/(a|(b|c)).txt\n" },
        { "a[|]b", "a[|]b\n" },
        { "\"x|y\"", "x|y\n" },
        { "left|right", "left|right\n" },
        { "left | right", "left | right\n" },
        { "plain", "plain\n" }
    };
    char path[80], command[192], buf[128];
    struct Process *self = (struct Process *)FindTask(NULL);
    unsigned int i, failures = 0;
    BPTR lock = BNULL, file;

    /* From a shell with _pchar set, verify actual delivery through PIPE:. */
    if (argc == 2 && !strcmp(argv[1], "READ"))
    {
        LONG n = Read(Input(), buf, 6);
        BOOL ok = n == 6 && !memcmp(buf, "piped\n", 6);
        bug("SHELL PIPE INPUT: %s\n", ok ? "pass" : "fail");
        return ok ? RETURN_OK : RETURN_FAIL;
    }

    for (i = 0; i < 100; ++i)
    {
        snprintf(path, sizeof(path), "RAM:shellpatterns-%lu-%u",
            (unsigned long)self->pr_TaskNum, i);
        lock = CreateDir(path);
        if (lock)
            break;
        if (IoErr() != ERROR_OBJECT_EXISTS)
            return RETURN_FAIL;
    }
    if (!lock)
        return RETURN_FAIL;
    UnLock(lock);

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        LONG n = -1, rc;
        char output[96];
        snprintf(output, sizeof(output), "%s/out", path);
        snprintf(command, sizeof(command), "Echo >%s %s\n", output, cases[i].args);
        rc = SystemTagList(command, NULL);
        file = Open(output, MODE_OLDFILE);
        if (file)
        {
            n = Read(file, buf, sizeof(buf));
            Close(file);
            DeleteFile(output);
        }
        if (rc != RETURN_OK || n != (LONG)strlen(cases[i].expected) ||
            memcmp(buf, cases[i].expected, n))
        {
            bug("SHELL PATTERNS FAIL %s (rc %ld, bytes %ld)\n", cases[i].args, rc, n);
            ++failures;
        }
    }
    DeleteFile(path);
    bug("SHELL PATTERNS TEST: %u failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
