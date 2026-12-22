/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exercise the shell with a missing C: command, as on CD32 boot media.
    Run with built-in If and Echo. For the DISK case, put a second copy
    of this program in the test volume's C directory under the name Echo.
*/

#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check(BOOL ok, CONST_STRPTR what)
{
    if (!ok)
    {
        bug("RESIDENT LOOKUP FAIL: %s\n", what);
        failures++;
    }
}

static BOOL matches(CONST_STRPTR path, CONST_STRPTR expected)
{
    char buf[32];
    BPTR file = Open(path, MODE_OLDFILE);
    LONG len;

    if (!file)
        return FALSE;
    len = Read(file, buf, sizeof(buf));
    Close(file);
    DeleteFile(path);
    return len == (LONG)strlen(expected) && !memcmp(buf, expected, len);
}

int main(int argc, char **argv)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    char name[48], dir[64], script[80], output[80], command[256];
    BPTR lock, file, payload;
    struct Segment *seg;

    if (argc == 2 && !strcmp(argv[1], "probe"))
    {
        PutStr("resident\n");
        return RETURN_OK;
    }

    snprintf(name, sizeof(name), "lookup-%lu", (unsigned long)me->pr_TaskNum);
    snprintf(dir, sizeof(dir), "RAM:%s", name);
    lock = CreateDir(dir);
    if (!lock)
        return RETURN_FAIL;
    UnLock(lock);
    snprintf(script, sizeof(script), "%s/script", dir);
    snprintf(output, sizeof(output), "%s/result", dir);

    /* The Lamborghini CD32 startup script branches on the controller
     * variable. FailAt 21 lets a missing If fall through to the first
     * branch. Record both decisions so either skipped command is visible. */
    file = Open(script, MODE_NEWFILE);
    if (file)
    {
        FPrintf(file, "FailAt 21\nSet paddle No\nC:iF \"$paddle\" EQ \"pl\"\n"
                      " Echo >%s bonus\nElse\n Echo >%s game\nEndIf\n"
                      "Set paddle Pl\nc:If \"$paddle\" EQ \"pl\"\n"
                      " Echo >>%s bonus\nElse\n Echo >>%s game\nEndIf\n",
                output, output, output, output);
        Close(file);
        snprintf(command, sizeof(command), "Execute %s\n", script);
        SystemTagList(command, NULL);
        check(matches(output, "game\nbonus\n"), "C:If selects the game unless Play is pressed");
        DeleteFile(script);
    }
    else
        check(FALSE, "create script");

    snprintf(command, sizeof(command), "c:%s/Echo >%s builtin\n", name, output);
    SystemTagList(command, NULL);
    check(matches(output, "builtin\n"), "missing C: path uses the command basename");
    snprintf(command, sizeof(command), "%s/Echo >%s wrong\n", dir, output);
    SystemTagList(command, NULL);
    check(!matches(output, "wrong\n"), "missing RAM: path does not run a built-in");

    if (argc == 2 && !strcmp(argv[1], "DISK"))
    {
        snprintf(command, sizeof(command), "C:Echo >%s probe\n", output);
        SystemTagList(command, NULL);
        check(matches(output, "resident\n"), "file on C: wins over built-in Echo");
    }

    payload = LoadSeg("PROGDIR:residentlookup");
    if (payload && AddSegment(name, payload, 0))
    {
        snprintf(command, sizeof(command), "C:%s >%s probe\n", name, output);
        SystemTagList(command, NULL);
        check(matches(output, "resident\n"), "C: finds a user resident");
        Forbid();
        seg = FindSegment(name, NULL, FALSE);
        check(seg && seg->seg_UC == 0, "shell releases the resident");
        check(seg && RemSegment(seg), "remove temporary resident");
        Permit();
    }
    else
    {
        if (payload)
            UnLoadSeg(payload);
        check(FALSE, "install temporary resident");
    }
    DeleteFile(dir);
    bug("RESIDENT LOOKUP TEST: %ld failures\n", (LONG)failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
