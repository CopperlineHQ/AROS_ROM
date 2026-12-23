/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Compile the production read loop against a drive which can continue
 * advancing while every DMA slot is full. Positions stand in for MSF. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint16_t UWORD;
typedef uint8_t UBYTE;
typedef void *APTR;
typedef int BOOL;
enum { FALSE, TRUE, CHCD_UNPAUSE, CHCD_MULTI, CDSTSF_PLAYING, CDSTSF_PAUSED,
    CDSTSF_SEARCH, CDSTSF_DIRECTION, AKIKO_CDPBX, AKIKO_CDFLAG,
    AKIKO_CDFLAG_ENABLE, CDERR_NotSpecified = 20, CDERR_SeekError = 30 };
struct sector { ULONG Data[1]; };
struct CD32Unit {
    struct { ULONG Status, ReadSpeed; } cu_CDInfo;
    ULONG cu_ReadNext, cu_ReadEnd, cu_TotalSectors;
    struct { struct { struct { ULONG MSF; } Position; } Entry; } cu_CDTOC[2];
    struct sector cu_Data[CD32_DATA_SLOTS];
};
static unsigned starts, first, copies, failures, timeout, broken;
static UWORD pending;
static ULONG CD32_XLSectorPosition(ULONG *data) { return *data; }
static ULONG bcdmsf2sec(ULONG *msf) { return *msf; }
static void sec2bcdmsf(ULONG n, UBYTE *p) { *p = n; }
static void CD32_PauseDrive(struct CD32Unit *cu) {}
static void CD32_Led(struct CD32Unit *cu, BOOL on) {}
static void CD32_CompleteSupersededPlay(struct CD32Unit *cu) {}
static UWORD readw(ULONG reg) { return CD32_PBX_MASK & ~pending; }
static void writew(UWORD bits, ULONG reg) { pending &= ~bits; }
static ULONG readl(ULONG reg) { return 0; }
static void writel(ULONG value, ULONG reg) {}
static LONG CD32_Cmd(struct CD32Unit *cu, UBYTE *cmd, int len, UBYTE *resp, int size)
{
    if (cmd[0] == CHCD_MULTI) {
        if (++starts > 2) abort();
        first = cmd[1];
        resp[1] = 2;
    }
    return 0;
}
static UWORD CD32_WaitForSector(struct CD32Unit *cu)
{
    if (!starts && timeout) return 0;
    cu->cu_Data[0].Data[0] = starts ? first++ + broken : 123;
    return pending = 1;
}
static void receive(APTR raw, APTR priv)
{
    if (((struct sector *)raw)->Data[0] != 40 + copies++) failures++;
}

#include "readloop.h"

int main(void)
{
    /* A missing second sector, an expired stream, a failed restart,
     * and a gap where no requested data has reached the ring yet. */
    for (unsigned i = 0; i < 4; i++) {
        struct CD32Unit cu = {0};
        cu.cu_CDInfo.ReadSpeed = 150;
        cu.cu_ReadNext = i == 3 ? 36 : 40;
        cu.cu_ReadEnd = 180;
        cu.cu_TotalSectors = 200;
        cu.cu_Data[0].Data[0] = cu.cu_ReadNext;
        starts = copies = 0;
        pending = 1;
        timeout = i == 1;
        broken = i == 2;
        LONG err = CD32_CmdRead(&cu, 40, 3, receive, NULL);
        if (starts != 1 || copies != (broken ? 1 : 3) ||
            err != (broken ? CDERR_SeekError : 0) || (broken && cu.cu_ReadEnd))
            failures++;
    }
    printf("CD STREAM REUSE: %u failures\n", failures);
    return failures ? 20 : 0;
}
