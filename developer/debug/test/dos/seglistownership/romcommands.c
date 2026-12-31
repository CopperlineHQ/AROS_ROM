/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run before Startup-Sequence installs any command overrides. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static BOOL command(CONST_STRPTR name, LONG type, BPTR *code)
{
    struct Segment *entry;
    BOOL ok;

    Forbid();
    entry = FindSegment(name, NULL, TRUE);
    ok = entry && entry->seg_UC == type && entry->seg_Seg;
    if (ok)
        *code = entry->seg_Seg;
    Permit();
    return ok;
}

int main(void)
{
    static const char *names[] = {
        "Alias", "Ask", "CD", "Echo", "Else", "EndCLI", "EndIf", "EndShell",
        "EndSkip", "Execute", "FailAt", "Fault", "If", "Lab", "NewShell",
        "Path", "Prompt", "Quit", "Resident", "Run", "Set", "Setenv", "Skip",
        "Stack", "Unset", "Unsetenv", "Why"
    };
    BPTR seg, shell, saved;
    ULONG found = 0, inRAM = 0;
    BOOL alias, disabled, restored;

    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i)
    {
        if (!command(names[i], CMD_INTERNAL, &seg))
            continue;
        if (TypeOfMem(AROS_SEG_DATA(seg)))
            ++inRAM;
        if (!AROS_SEG_SIZE(seg) && !AROS_SEG_NEXT(seg))
            ++found;
    }

    alias = command("NewShell", CMD_INTERNAL, &shell) &&
            command("NewCLI", CMD_INTERNAL, &seg) && seg == shell;

    /* The command entry must still be writable even though the code is
     * shared. Always try to re-enable Why after a successful removal. */
    if (!command("Why", CMD_INTERNAL, &saved) ||
        SystemTagList("Resident Why REMOVE", NULL) != RETURN_OK)
        return RETURN_FAIL;
    disabled = command("Why", CMD_DISABLED, &seg) && seg == saved;
    restored = SystemTagList("Resident Why REPLACE", NULL) == RETURN_OK &&
               command("Why", CMD_INTERNAL, &seg) && seg == saved;
    bug("ROM COMMANDS TEST: %lu found, %lu in RAM, alias %ld, disable %ld, restore %ld\n",
        found, inRAM, (LONG)alias, (LONG)disabled, (LONG)restored);
    return found == sizeof(names) / sizeof(*names) && !inRAM &&
           alias && disabled && restored ? RETURN_OK : RETURN_FAIL;
}
