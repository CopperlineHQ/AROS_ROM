/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <proto/exec.h>
#include <proto/mathieeesingbas.h>
#include <proto/oop.h>
#include <string.h>

static BOOL loaded(const char *name, struct List *list)
{
    BOOL found;
    Forbid();
    found = FindName(list, name) != NULL;
    Permit();
    return found;
}

static BOOL try_library(const char *name)
{
    struct Library *lib = OpenLibrary(name, 0);
    if (!lib)
        return FALSE;
    CloseLibrary(lib);
    return TRUE;
}

/* The single-precision library must be callable on a bare ROM boot,
 * including machines that defer its initialization until first open. */
static BOOL try_math(void)
{
    struct Library *MathIeeeSingBasBase = OpenLibrary("mathieeesingbas.library", 40);
    BOOL passed;

    if (!MathIeeeSingBasBase)
        return FALSE;
    passed = IEEESPFix(0x40600000) == 3; /* IEEE single 3.5 */
    CloseLibrary(MathIeeeSingBasBase);
    return passed;
}

static BOOL try_device(const char *name)
{
    struct IOStdReq request = {0};
    request.io_Message.mn_Length = sizeof(request);
    if (OpenDevice(name, 255, (struct IORequest *)&request, 0) == 0)
        CloseDevice((struct IORequest *)&request);
    return loaded(name, &SysBase->DeviceList);
}

int main(int argc, char **argv)
{
    BOOL expect_eager = argc > 1 && strcmp(argv[1], "eager") == 0;
    static const char *const libraries_to_check[] =
    {
        "bus.hidd", "storage.hidd", "partition.library", "ata_gayle.hidd", "mathieeesingbas.library"
    };
    static const char *const devices_to_check[] = { "cd.device", "ata.device", "ramdrive.device" };
    BOOL boot_policy_ok = loaded("lowlevel.library", &SysBase->LibList);
    unsigned int i;

    for (i = 0; i < sizeof(libraries_to_check) / sizeof(*libraries_to_check); ++i)
        boot_policy_ok &= loaded(libraries_to_check[i], &SysBase->LibList) == expect_eager;
    for (i = 0; i < sizeof(devices_to_check) / sizeof(*devices_to_check); ++i)
        boot_policy_ok &= loaded(devices_to_check[i], &SysBase->DeviceList) == expect_eager;

    /* A public class must still be found when its library has never been opened. */
    BOOL storage = OOP_FindClass("hidd.storage.bus") && OOP_FindClass("hidd.bus");
    BOOL ata = OOP_FindClass("hidd.ata") && OOP_FindClass("hidd.ata.bus");
    BOOL libraries = try_library("ata_gayle.hidd") && try_library("lowlevel.library") &&
        try_library("partition.library") && try_math();
    BOOL devices = try_device("cd.device") && try_device("ramdrive.device") && try_device("ata.device");
    BOOL passed = boot_policy_ok && storage && ata && libraries && devices;

    bug("RESIDENT AUTOLOAD: policy %ld, storage %ld, ATA %ld, libraries %ld, devices %ld\n",
        (LONG)boot_policy_ok, (LONG)storage, (LONG)ata, (LONG)libraries, (LONG)devices);
    bug("RESIDENT AUTOLOAD TEST: %s\n", passed ? "pass" : "fail");
    return passed ? RETURN_OK : RETURN_FAIL;
}
