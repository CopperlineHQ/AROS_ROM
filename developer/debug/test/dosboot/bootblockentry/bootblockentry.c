/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    dosboot must enter a boot block the way Kickstart does: A0 at the
    start of the boot block, A1 the IORequest that read it, A6 SysBase,
    and the condition codes of the IORequest's io_Offset. Some boot
    blocks begin with a conditional branch on those (How To Skin A Cat
    runs its text "Melon Dezign!" as code). Boot blocks need not
    preserve D2-D7 and A2-A6, which Kickstart saves around the call.

    The production CallBootBlockCode() is linked in and run on a boot
    block made here, which records its entry state and then trashes
    every register it may.
*/

#include <aros/debug.h>
#include <exec/execbase.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <libraries/expansionbase.h>
#include <proto/exec.h>

#define CCR_C   0x01
#define CCR_V   0x02
#define CCR_Z   0x04
#define CCR_N   0x08
#define CCR_NZVC (CCR_N | CCR_Z | CCR_V | CCR_C)

#define BOOTBLOCK_SIZE 1024
#define NUM_KEPT 11     /* D2-D7, A2-A6 */

VOID_FUNC CallBootBlockCode(APTR bootcode, struct IOStdReq *io,
    struct ExpansionBase *ExpansionBase);

/* Written by the boot block. */
static volatile struct
{
    UWORD ccr;
    UWORD pad;
    APTR a0, a1, a6;
} entry;

/* The registers CallKeepRegs() finds after CallBootBlockCode(). */
ULONG regsafter[NUM_KEPT];
const ULONG regsbefore[NUM_KEPT] =
{
    0x5eed0002, 0x5eed0003, 0x5eed0004, 0x5eed0005, 0x5eed0006, 0x5eed0007,
    0x5eeda002, 0x5eeda003, 0x5eeda004, 0x5eeda005, 0x5eeda006
};

VOID_FUNC CallKeepRegs(APTR bootcode, struct IOStdReq *io,
    struct ExpansionBase *ExpansionBase);

/*
 * Call CallBootBlockCode() as C code would, with D2-D7 and A2-A6 set to
 * regsbefore[], and store what they hold after it returns in regsafter[].
 */
asm (
"       .text\n"
"       .balign 2\n"
"       .globl CallKeepRegs\n"
"CallKeepRegs:\n"
"       movem.l %d2-%d7/%a2-%a6,-(%sp)\n"
"       move.l  56(%sp),-(%sp)\n"   /* ExpansionBase */
"       move.l  56(%sp),-(%sp)\n"   /* io */
"       move.l  56(%sp),-(%sp)\n"   /* bootcode */
"       movem.l regsbefore,%d2-%d7/%a2-%a6\n"
"       jsr     CallBootBlockCode\n"
"       lea     12(%sp),%sp\n"
"       movem.l %d2-%d7/%a2-%a6,regsafter\n"
"       movem.l (%sp)+,%d2-%d7/%a2-%a6\n"
"       rts\n"
);

static void Init(void)
{
}

static UWORD *PutWord(UWORD *p, UWORD w)
{
    *p++ = w;
    return p;
}

static UWORD *PutLong(UWORD *p, ULONG l)
{
    *p++ = l >> 16;
    *p++ = l & 0xffff;
    return p;
}

static void MakeBootBlock(UBYTE *bb)
{
    UWORD *p = (UWORD *)(bb + 12);
    int reg;

    bb[0] = 'D'; bb[1] = 'O'; bb[2] = 'S'; bb[3] = 0;

    /* move.w ccr,d0 (move.w sr,d0 on a 68000), which leaves them alone */
    p = PutWord(p, (SysBase->AttnFlags & AFF_68010) ? 0x42c0 : 0x40c0);
    p = PutWord(p, 0x33c0);             /* move.w d0,entry.ccr */
    p = PutLong(p, (ULONG)&entry.ccr);
    p = PutWord(p, 0x23c8);             /* move.l a0,entry.a0 */
    p = PutLong(p, (ULONG)&entry.a0);
    p = PutWord(p, 0x23c9);             /* move.l a1,entry.a1 */
    p = PutLong(p, (ULONG)&entry.a1);
    p = PutWord(p, 0x23ce);             /* move.l a6,entry.a6 */
    p = PutLong(p, (ULONG)&entry.a6);

    for (reg = 2; reg <= 7; reg++)
        p = PutWord(p, 0x7055 | (reg << 9));    /* moveq #$55,dN */
    for (reg = 2; reg <= 6; reg++)
    {
        p = PutWord(p, 0x207c | (reg << 9));    /* movea.l #$55555555,aN */
        p = PutLong(p, 0x55555555);
    }

    p = PutWord(p, 0x207c);             /* movea.l #Init,a0 */
    p = PutLong(p, (ULONG)Init);
    p = PutWord(p, 0x7000);             /* moveq #0,d0 */
    p = PutWord(p, 0x4e75);             /* rts */
}

static ULONG RunCase(UBYTE *bb, ULONG offset, UWORD wantccr)
{
    struct IOStdReq io = { };
    struct ExpansionBase eb = { };
    VOID_FUNC init;
    ULONG failures = 0;
    int i;

    io.io_Data = bb;
    io.io_Length = BOOTBLOCK_SIZE;
    io.io_Offset = offset;
    io.io_Actual = BOOTBLOCK_SIZE;

    entry.ccr = 0xffff;
    entry.a0 = entry.a1 = entry.a6 = NULL;

    init = CallKeepRegs(bb + 12, &io, &eb);

    if ((entry.ccr & CCR_NZVC) != wantccr)
    {
        bug("BOOTBLOCK ENTRY FAIL: offset %lu: condition codes %02lx, want %02lx\n",
            offset, (ULONG)(entry.ccr & CCR_NZVC), (ULONG)wantccr);
        failures++;
    }
    if (entry.a0 != bb)
    {
        bug("BOOTBLOCK ENTRY FAIL: A0 %p, want the boot block at %p\n",
            entry.a0, bb);
        failures++;
    }
    if (entry.a1 != &io)
    {
        bug("BOOTBLOCK ENTRY FAIL: A1 %p, want the IORequest at %p\n",
            entry.a1, &io);
        failures++;
    }
    if (entry.a6 != SysBase)
    {
        bug("BOOTBLOCK ENTRY FAIL: A6 %p, want SysBase %p\n", entry.a6, SysBase);
        failures++;
    }
    if (init != Init)
    {
        bug("BOOTBLOCK ENTRY FAIL: init %p, want %p\n", init, Init);
        failures++;
    }
    for (i = 0; i < NUM_KEPT; i++)
    {
        if (regsafter[i] != regsbefore[i])
        {
            bug("BOOTBLOCK ENTRY FAIL: %c%ld is %08lx after the call, was %08lx\n",
                i < 6 ? 'D' : 'A', (LONG)(i < 6 ? i + 2 : i - 4),
                regsafter[i], regsbefore[i]);
            failures++;
        }
    }

    return failures;
}

int main(void)
{
    UBYTE *bb;
    ULONG failures;

    bb = AllocMem(BOOTBLOCK_SIZE, MEMF_CHIP | MEMF_CLEAR);
    if (!bb)
    {
        bug("BOOTBLOCK ENTRY FAIL: no memory\n");
        return 20;
    }

    MakeBootBlock(bb);
    CacheClearE(bb, BOOTBLOCK_SIZE, CACRF_ClearI | CACRF_ClearD);

    /* A floppy's boot block is at offset 0: Z set, N, V and C clear. */
    failures = RunCase(bb, 0, CCR_Z);
    /* A partition's starts further in: no condition code set. */
    failures += RunCase(bb, 0x00100000, 0);

    FreeMem(bb, BOOTBLOCK_SIZE);

    bug("BOOTBLOCK ENTRY TEST: %lu failure(s)\n", failures);

    return failures ? 20 : 0;
}
