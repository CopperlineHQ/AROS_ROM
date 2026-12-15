/*
 * Copyright (C) 2026, The AROS Development Team. All rights reserved.
 *
 * Read-only CDTV system preferences for CD32. The ROM resident is opened
 * on demand and has no task, backing store or dependency on a disc.
 */
#include <aros/asmcall.h>
#include <exec/errors.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <graphics/monitor.h>
#include <proto/exec.h>

#include "cd_intern.h"

extern const char GM_UNIQUENAME(LibID)[];
extern const struct Resident cd_CdtvResident;

#define BMERR_BADRANGE (-10)

/* The unit is a bookmark ID. CDTVPrefs uses the first two big-endian
 * words as the display origin. Keep the remaining CD32 defaults intact. */
static const struct {
    ULONG id;
    ULONG size;
    UWORD data[6];
} prefs = {
    0x00010001, 12,
    { STANDARD_VIEW_X, STANDARD_VIEW_Y, 2, 0x7fff, 7, 0 }
};

/* Exec serializes device opens, closes and expunges with Forbid(). */
static void releaseUnused(struct Device *base)
{
    struct Library *lib = &base->dd_Library;

    if (!lib->lib_OpenCnt) {
        Remove(&lib->lib_Node);
        FreeMem((UBYTE *)base - lib->lib_NegSize, lib->lib_NegSize + lib->lib_PosSize);
    }
}

AROS_LH3(void, Open,
    AROS_LHA(struct IORequest *, io, A1),
    AROS_LHA(ULONG, unit, D0),
    AROS_LHA(ULONG, flags, D1),
    struct Device *, base, 1, bookmark)
{
    AROS_LIBFUNC_INIT

    /* Only the native driver with a registered Akiko unit identifies a
     * CD32. Other Amigas can have an unrelated cd.device installed. */
    struct cdBase *cd = (APTR)FindName(&SysBase->DeviceList, MOD_NAME_STRING);
    if (unit != prefs.id || !cd ||
        cd->cb_Device.dd_Library.lib_IdString != GM_UNIQUENAME(LibID) + 6 ||
        !cd->cb_MaxUnit) {
        io->io_Error = IOERR_OPENFAIL;
        releaseUnused(base);
        return;
    }
    base->dd_Library.lib_OpenCnt++;
    io->io_Unit = (struct Unit *)&prefs;
    io->io_Message.mn_Node.ln_Type = NT_REPLYMSG;
    io->io_Error = 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(BPTR, Close,
    AROS_LHA(struct IORequest *, io, A1),
    struct Device *, base, 2, bookmark)
{
    AROS_LIBFUNC_INIT
    base->dd_Library.lib_OpenCnt--;
    releaseUnused(base);
    return BNULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Expunge, struct Device *, base, 3, bookmark)
{
    AROS_LIBFUNC_INIT
    releaseUnused(base);
    return BNULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(BPTR, Reserved, struct Device *, base, 4, bookmark)
{
    AROS_LIBFUNC_INIT
    return BNULL;
    AROS_LIBFUNC_EXIT
}

static BYTE readPrefs(struct IOStdReq *io)
{
    /* CDTVPrefs leaves mn_Length unset. Reject an explicitly short
     * request before accessing any fields beyond struct IORequest. */
    if (io->io_Message.mn_Length && io->io_Message.mn_Length < sizeof(*io))
        return IOERR_BADLENGTH;

    io->io_Actual = 0;
    if (io->io_Offset > prefs.size || io->io_Length > prefs.size - io->io_Offset)
        return BMERR_BADRANGE;
    if (io->io_Length) {
        if (!io->io_Data)
            return IOERR_BADADDRESS;
        CopyMem((const UBYTE *)prefs.data + io->io_Offset, io->io_Data, io->io_Length);
        io->io_Actual = io->io_Length;
    }
    return 0;
}

AROS_LH1(void, BeginIO,
    AROS_LHA(struct IORequest *, io, A1),
    struct Device *, base, 5, bookmark)
{
    AROS_LIBFUNC_INIT

    io->io_Error = io->io_Command == CMD_READ ?
        readPrefs((struct IOStdReq *)io) : IOERR_NOCMD;
    if (!(io->io_Flags & IOF_QUICK))
        ReplyMsg(&io->io_Message);

    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, AbortIO,
    AROS_LHA(struct IORequest *, io, A1),
    struct Device *, base, 6, bookmark)
{
    AROS_LIBFUNC_INIT
    /* All requests complete inside BeginIO. */
    return 0;
    AROS_LIBFUNC_EXIT
}

static const APTR vectors[] = {
    &AROS_SLIB_ENTRY(Open, bookmark, 1),
    &AROS_SLIB_ENTRY(Close, bookmark, 2),
    &AROS_SLIB_ENTRY(Expunge, bookmark, 3),
    &AROS_SLIB_ENTRY(Reserved, bookmark, 4),
    &AROS_SLIB_ENTRY(BeginIO, bookmark, 5),
    &AROS_SLIB_ENTRY(AbortIO, bookmark, 6),
    (APTR)-1
};

static const struct {
    IPTR size;
    const APTR *functions;
    APTR data;
    APTR init;
} initTable = { sizeof(struct Device), vectors, NULL, NULL };

/* Keep the resident chain in link order: cd -> bookmark -> cdtv. */
__section(".text.romtag") const struct Resident cd_BookmarkResident = {
    RTC_MATCHWORD, &cd_BookmarkResident, (APTR)&cd_CdtvResident,
    RTF_AUTOINIT, 40, NT_DEVICE, 0, "bookmark.device",
    "bookmark.device 40.0 (" MOD_DATE_STRING ")\r\n", (APTR)&initTable
};
