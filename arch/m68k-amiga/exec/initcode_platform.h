/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef EXEC_INITCODE_PLATFORM_H
#define EXEC_INITCODE_PLATFORM_H

#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/expansion.h>

#include "resident_policy.h"

static const struct DeferredResident amiga_deferred_residents[] =
{
    { "bus.hidd", NT_LIBRARY },
    { "storage.hidd", NT_LIBRARY, "bus.hidd", NT_LIBRARY },
    { "partition.library", NT_LIBRARY },
    { "cd.device", NT_DEVICE },
    { "ata.device", NT_DEVICE, "storage.hidd", NT_LIBRARY },
    { "ata_gayle.hidd", NT_LIBRARY, "ata.device", NT_DEVICE },
    { "mathieeesingbas.library", NT_LIBRARY },
    { "ramdrive.device", NT_DEVICE },
    { "inputclass.hidd", NT_LIBRARY },
    { "keyboard.hidd", NT_LIBRARY, "inputclass.hidd", NT_LIBRARY, "amigakbd.hidd" },
    { "mouse.hidd", NT_LIBRARY, "inputclass.hidd", NT_LIBRARY, "amigamouse.hidd" },
    { "amigakbd.hidd", NT_LIBRARY, "keyboard.hidd", NT_LIBRARY },
    { "amigamouse.hidd", NT_LIBRARY, "mouse.hidd", NT_LIBRARY },
    { NULL }
};

static const struct DeferredClass amiga_deferred_classes[] =
{
    { "hidd.bus", "bus.hidd", NT_LIBRARY },
    { "hidd.storage", "storage.hidd", NT_LIBRARY },
    { "hidd.storage.controller", "storage.hidd", NT_LIBRARY },
    { "hidd.storage.bus", "storage.hidd", NT_LIBRARY },
    { "hidd.storage.unit", "storage.hidd", NT_LIBRARY },
    { "hidd.ata", "ata.device", NT_DEVICE },
    { "hidd.ata.bus", "ata.device", NT_DEVICE },
    { "hidd.input", "inputclass.hidd", NT_LIBRARY },
    { "hw.input", "inputclass.hidd", NT_LIBRARY },
    { "hidd.input.kbd", "amigakbd.hidd", NT_LIBRARY },
    { "hw.input.kbd", "amigakbd.hidd", NT_LIBRARY },
    { "hidd.kbd.hw", "amigakbd.hidd", NT_LIBRARY },
    { "hidd.input.mouse", "amigamouse.hidd", NT_LIBRARY },
    { "hw.input.mouse", "amigamouse.hidd", NT_LIBRARY },
    { "hidd.amiga.mouse", "amigamouse.hidd", NT_LIBRARY },
    { NULL }
};

static BOOL amiga_is_boot_rom(const struct Resident *resident)
{
    IPTR address = (IPTR)resident;

    /* A KickTag in RAM can replace even a module with a built-in name. */
    return (address >= 0xe00000 && address < 0xe80000) ||
           (address >= 0xf80000 && address < 0x1000000);
}

static const struct DeferredResidentPolicy amiga_resident_policy =
{
    .resource = { .ln_Type = NT_RESOURCE, .ln_Name = DEFERRED_RESIDENT_RESOURCE },
    .residents = amiga_deferred_residents,
    .classes = amiga_deferred_classes,
    .is_boot_rom = amiga_is_boot_rom,
};

static inline const struct DeferredResidentPolicy *PrepareResidentPolicy(struct ExecBase *SysBase)
{
    struct ExpansionBase *ExpansionBase;
    struct DeferredResidentPolicy *policy;
    BOOL plain_machine;

    /* A reset-persistent module may need one of these residents at cold start.
     * Both 512 KiB Chip + 512 KiB Slow and 1 MiB Chip-only machines
     * need the memory saved by deferral. */
    if (SysBase->KickTagPtr ||
        (SysBase->AttnFlags & (AFF_68020 | AFF_68030 | AFF_68040 | AFF_68060)) ||
        AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024 ||
        (UBYTE)ReadGayle())
        return NULL;

    ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library", 0);
    if (!ExpansionBase)
        return NULL;

    plain_machine = FindConfigDev(NULL, -1, -1) == NULL;
    CloseLibrary((struct Library *)ExpansionBase);
    if (!plain_machine)
        return NULL;

    policy = OpenResource(DEFERRED_RESIDENT_RESOURCE);
    if (!policy)
    {
        policy = AllocMem(sizeof(*policy), MEMF_PUBLIC);
        if (policy)
        {
            *policy = amiga_resident_policy;
            AddResource(&policy->resource);
        }
    }
    return policy;
}

#endif
