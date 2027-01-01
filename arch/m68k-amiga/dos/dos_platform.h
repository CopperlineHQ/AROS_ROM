#ifndef DOS_PLATFORM_H
#define DOS_PLATFORM_H

/* Copyright (C) 2026-2027, The AROS Development Team. All rights reserved. */

struct IntuitionBase;
BOOL dos_PrivateDisplay(struct IntuitionBase *ibase);
#define DOS_PRIVATE_DISPLAY(ibase) dos_PrivateDisplay(ibase)

LONG dos_PreferredHunk(const ULONG *sizes, ULONG count);
#define DOS_PREFERRED_HUNK dos_PreferredHunk

APTR dos_AllocCLIStack(ULONG size);
#define DOS_ALLOC_CLI_STACK(size) dos_AllocCLIStack(size)

APTR dos_AllocCommandStack(BPTR segList, ULONG stacksize);
void dos_FreeCommandStack(APTR stack, ULONG stacksize);
BOOL dos_GuardPackedRead(BPTR file, APTR buffer);

#define DOS_ALLOC_COMMAND_STACK(seg, size) dos_AllocCommandStack((seg), (size))
#define DOS_FREE_COMMAND_STACK(stack, size) dos_FreeCommandStack((stack), (size))
#define KINGPIN_PACKED_SIZE 189523
#define DOS_ALLOW_READ(file, buffer, length) \
    ((length) != KINGPIN_PACKED_SIZE || dos_GuardPackedRead((file), (buffer)))

/* DOS launches commands on a separate stack. A 4 KiB command stack
 * overruns on nested Run/System calls even when the console is idle. */
#define PROC_STACKSIZE     6144
/* Only a standalone process asking for a smaller stack may use the
 * smaller floor. Shells and RunCommand still need the full command stack. */
#define PROC_MINSTACKSIZE(cli, requested) ((cli) || !(requested) ? PROC_STACKSIZE : 4096)

/* A 512 KiB Chip + 512 KiB Slow machine reports its Slow bank as FAST.
 * Keep stream buffers small on the whole 1 MiB class of machines, while
 * retaining the 4 KiB default when more RAM and space in FAST are available.
 */
#define IOBUFSIZE          ((AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024 && \
                             AvailMem(MEMF_FAST | MEMF_LARGEST) >= 4096) ? 4096 : 1024)

/* AmigaDOS leaves an NP_Seglist supplied by the caller in its ownership
 * unless the caller sets NP_FreeSeglist. */
#define DOS_DEFAULT_FREESEGLIST FALSE

/* The native ROM can reuse its boot process for the Initial CLI. */
#define DOS_REUSE_BOOT_PROCESS

struct MsgPort;
struct DosPacket;
struct ExecBase;
/* Weak: resolved against the ROM's con-handler, NULL in a standalone link. */
BOOL NativeBootConReadPacket(struct MsgPort *, struct DosPacket *, struct MsgPort *, struct ExecBase *)
    __attribute__((weak));
#define DOS_BOOT_CONSOLE_READ(port, dp, reply, sysbase) \
    (NativeBootConReadPacket && NativeBootConReadPacket(port, dp, reply, sysbase))

#endif
