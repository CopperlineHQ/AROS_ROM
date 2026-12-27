/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc:
*/

#ifndef  DOS_NEWCLIPROC_H
#define  DOS_NEWCLIPROC_H

#include <dos/cliinit.h>

/* Shared code between CliInitRun() and CliInitNewcli()
 */
ULONG internal_CliInitAny(struct DosPacket *dp, APTR DOSBase);

struct ExtArg
{
    BPTR    ea_CES;
    LONG    ea_Flags;
};

#define EAF_CLOSECES (1L << 0)
#define EAF_INITIALCOMMAND (1L << 1)
#define EAF_AUTOCONSOLE (1L << 2)
#define EAF_ERRORFOLLOWSOUTPUT (1L << 3)

#endif /* DOS_NEWCLIPROC_H */
