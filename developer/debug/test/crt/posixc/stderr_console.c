/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run from the interactive boot CLI without explicit redirection.
 * A missing DOS error handle means stderr follows the output console. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <unistd.h>

int main(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    if (me->pr_CES || !IsInteractive(Output()))
    {
        bug("STDERR CONSOLE SKIP: requires implicit interactive error output\n");
        return RETURN_WARN;
    }
    BOOL ok = isatty(STDERR_FILENO) && write(STDERR_FILENO, "error\n", 6) == 6 &&
        isatty(STDOUT_FILENO) && write(STDOUT_FILENO, "output\n", 7) == 7;
    bug("STDERR CONSOLE: %s\n", ok ? "pass" : "fail");
    return ok ? RETURN_OK : RETURN_FAIL;
}
