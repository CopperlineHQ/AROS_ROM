/*
 * Copyright (C) 2026, The AROS Development Team. All rights reserved.
 *
 * CDTV compatibility for the native Amiga CD unit. The ROM loader finds
 * this second resident on demand. No task, DMA storage or mount of its own.
 */

#include <aros/asmcall.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <proto/exec.h>

#include "cd_intern.h"

struct CDTVBase {
    struct Device device;
    struct IOStdReq native;
};

extern const char GM_UNIQUENAME(End)[];
extern const char GM_UNIQUENAME(LibID)[];

static void freeBase(struct CDTVBase *base)
{
    struct Library *lib = &base->device.dd_Library;
    FreeMem((UBYTE *)base - lib->lib_NegSize, lib->lib_NegSize + lib->lib_PosSize);
}

static AROS_UFH3(struct CDTVBase *, initCDTV,
    AROS_UFHA(struct CDTVBase *, base, D0),
    AROS_UFHA(BPTR, segList, A0),
    AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT

    /* Only our own ROM driver understands the shared unit and dispatch.
     * A disk-loaded replacement may have an entirely different layout. */
    struct Node *node;

    Forbid();
    node = FindName(&SysBase->DeviceList, MOD_NAME_STRING);
    if (node && ((struct Library *)node)->lib_IdString != GM_UNIQUENAME(LibID) + 6)
        node = NULL;
    Permit();
    if (node) {
        base->device.dd_Library.lib_Revision = 3;
        base->native.io_Message.mn_Length = sizeof(base->native);
        if (!OpenDevice(MOD_NAME_STRING, 0, (struct IORequest *)&base->native, 0)) {
            if (base->native.io_Device == (struct Device *)node)
                return base;
            CloseDevice((struct IORequest *)&base->native);
        }
    }
    freeBase(base);
    return NULL;

    AROS_USERFUNC_EXIT
}

/* Exec serializes device open, close and expunge with Forbid(). The code
 * lives in ROM, so the final close can release the base immediately. */
static void releaseUnused(struct CDTVBase *base)
{
    if (!base->device.dd_Library.lib_OpenCnt) {
        Remove(&base->device.dd_Library.lib_Node);
        CloseDevice((struct IORequest *)&base->native);
        freeBase(base);
    }
}

AROS_LH3(void, Open,
    AROS_LHA(struct IORequest *, io, A1),
    AROS_LHA(ULONG, unit, D0),
    AROS_LHA(ULONG, flags, D1),
    struct CDTVBase *, base, 1, cdtv)
{
    AROS_LIBFUNC_INIT

    if (unit != 0) {
        io->io_Error = CDERR_OPENFAIL;
        releaseUnused(base);
        return;
    }
    base->device.dd_Library.lib_OpenCnt++;
    io->io_Unit = base->native.io_Unit;
    io->io_Message.mn_Node.ln_Type = NT_REPLYMSG;
    io->io_Error = 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(BPTR, Close,
    AROS_LHA(struct IORequest *, io, A1),
    struct CDTVBase *, base, 2, cdtv)
{
    AROS_LIBFUNC_INIT

    base->device.dd_Library.lib_OpenCnt--;
    releaseUnused(base);
    return BNULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Expunge, struct CDTVBase *, base, 3, cdtv)
{
    AROS_LIBFUNC_INIT
    releaseUnused(base);
    return BNULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Reserved, struct CDTVBase *, base, 4, cdtv)
{
    AROS_LIBFUNC_INIT
    return BNULL;
    AROS_LIBFUNC_EXIT
}

/* Both vectors operate on io_Unit. Keep the original request, reply port
 * and device identity through asynchronous completion and AbortIO. */
AROS_LD1(void, BeginIO, AROS_LDA(struct IORequest *, io, A1),
    LIBBASETYPEPTR, LIBBASE, 5, cd);
AROS_LD1(LONG, AbortIO, AROS_LDA(struct IORequest *, io, A1),
    LIBBASETYPEPTR, LIBBASE, 6, cd);

static const APTR vectors[] = {
    &AROS_SLIB_ENTRY(Open, cdtv, 1),
    &AROS_SLIB_ENTRY(Close, cdtv, 2),
    &AROS_SLIB_ENTRY(Expunge, cdtv, 3),
    &AROS_SLIB_ENTRY(Reserved, cdtv, 4),
    &AROS_SLIB_ENTRY(BeginIO, cd, 5),
    &AROS_SLIB_ENTRY(AbortIO, cd, 6),
    (APTR)-1
};

static const struct {
    IPTR size;
    const APTR *functions;
    APTR data;
    APTR init;
} initTable = { sizeof(struct CDTVBase), vectors, NULL, (APTR)initCDTV };

__section(".text.romtag") const struct Resident cd_CdtvResident = {
    RTC_MATCHWORD, &cd_CdtvResident, (APTR)GM_UNIQUENAME(End),
    RTF_AUTOINIT, 40, NT_DEVICE, 0, "cdtv.device",
    "cdtv.device 40.3 (" MOD_DATE_STRING ")\r\n", (APTR)&initTable
};
