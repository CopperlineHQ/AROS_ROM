/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run after a fresh ROM boot, before other programs open nonvolatile.library.
    On a CD32, run with a blank test EEPROM.
*/

#define DEBUG 1
#include <aros/debug.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/nonvolatile.h>

#include <string.h>

struct Library *NonvolatileBase;

int main(void)
{
    char app[] = "AROS-NV-TEST";
    char item[] = "first-open";
    char data[10] = "AROS test";
    BOOL already_open;
    APTR existing;
    APTR copy;
    BOOL deleted;
    BOOL match;
    int failures = 0;

    Forbid();
    already_open = FindName(&SysBase->LibList, "nonvolatile.library") ||
                   FindName(&SysBase->LibList, "nvdisk.library");
    Permit();
    if (already_open)
    {
        bug("FAIL: nonvolatile storage was initialized at boot\n");
        failures++;
    }

    NonvolatileBase = OpenLibrary("nonvolatile.library", 40);
    if (!NonvolatileBase)
    {
        bug("FAIL: first OpenLibrary(nonvolatile.library)\n");
        return RETURN_FAIL;
    }

    existing = GetCopyNV(app, item, TRUE);
    if (existing)
    {
        FreeNVData(existing);
        bug("FAIL: test item already exists\n");
        failures++;
    }
    else if (StoreNV(app, item, data, 1, TRUE) != 0)
    {
        bug("FAIL: StoreNV after first open\n");
        failures++;
    }
    else
    {
        copy = GetCopyNV(app, item, TRUE);
        match = copy && memcmp(data, copy, sizeof(data)) == 0;
        if (copy)
            FreeNVData(copy);
        deleted = DeleteNV(app, item, TRUE);
        if (!match || !deleted)
        {
            bug("FAIL: nonvolatile read/delete (%d/%d)\n", match, deleted);
            failures++;
        }
    }

    CloseLibrary(NonvolatileBase);
    bug("NV FIRST OPEN %d failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
