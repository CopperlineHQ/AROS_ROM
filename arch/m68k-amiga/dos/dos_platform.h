#ifndef DOS_PLATFORM_H
#define DOS_PLATFORM_H

/* Amiga interrupts and exceptions use the supervisor stack.  Keep a
 * conservative default for arbitrary applications.  A 4 KiB process stack
 * is not sufficient for all legacy CLI paths through AROS DOS/Exec. */
#define PROC_STACKSIZE     8192
#define PROC_MINSTACKSIZE  PROC_STACKSIZE

/* A 512 KiB Chip + 512 KiB Slow machine reports its Slow bank as FAST.
 * Keep stream buffers small on the whole 1 MiB class of machines, while
 * retaining the 4 KiB default when more RAM and space in FAST are available.
 */
#define IOBUFSIZE          ((AvailMem(MEMF_PUBLIC | MEMF_TOTAL) > 1024 * 1024 && \
                             AvailMem(MEMF_FAST | MEMF_LARGEST) >= 4096) ? 4096 : 1024)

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
