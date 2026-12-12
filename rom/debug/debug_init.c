/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#include <aros/config.h>
#include <aros/debug.h>
#include <aros/kernel.h>
#include <aros/symbolsets.h>
#include <proto/exec.h>
#include <proto/kernel.h>

#include <inttypes.h>

#include "debug_intern.h"

static int Debug_Init(struct DebugBase *DebugBase)
{
    struct TagItem *bootMsg;
    struct ELF_ModuleInfo *kmod;

    KernelBase = OpenResource("kernel.resource");
    if (!KernelBase)
            return FALSE;

    NEWLIST(&DebugBase->db_Modules);
    InitSemaphore(&DebugBase->db_ModSem);

    bootMsg = KrnGetBootInfo();
    kmod = (struct ELF_ModuleInfo *)LibGetTagData(KRN_DebugInfo, 0, bootMsg);


    for (; kmod; kmod = kmod->Next)
    {
        RegisterModule_ELF(kmod->Name, BNULL, kmod->eh, kmod->sh, (struct Library *)DebugBase);
    }

    /* Let the kernel's backtraces and trap handlers name addresses */
    KrnRegisterSymResolver(Debug_SymResolver, DebugBase);


    D(bug("[Debug] Debug_Init() done\n"));
    return 1;
}

ADD2INITLIB(Debug_Init, 0)
