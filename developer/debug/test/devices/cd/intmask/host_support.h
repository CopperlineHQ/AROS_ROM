/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "cd32.h"
typedef uint32_t ULONG;
#define VOID void
typedef uint8_t UBYTE;
typedef uint16_t UWORD;
struct IORequest { int complete; };
struct FakeCDBase { struct IORequest cb_TimerRequest; };
#define TRUE 1
#define SIGF_SINGLE 16
#define CDERR_NotSpecified 20
#define D(x)
struct CD32Misc { UBYTE Response[256]; };
struct CD32Unit {
    struct FakeCDBase *cu_CDBase;
    ULONG cu_IntEnable;
    UBYTE cu_RxHead;
    struct CD32Misc *cu_Misc;
    void *cu_Task, *cu_PlayRequest;
    int cu_PlayError, cu_PlayDone;
};
static UBYTE tail, comparator;
static unsigned packets, signals;
static UBYTE readb(ULONG addr)
{
    if (addr != AKIKO_CDRXINX) abort();
    return tail;
}
static void writeb(UBYTE value, ULONG addr)
{
    if (addr != AKIKO_CDRXCMP) abort();
    comparator = value;
}
static void Signal(void *task, ULONG mask)
{
    if (mask != SIGF_SINGLE) abort();
    signals++;
}
static int CD32_HandleUnsolicited(struct CD32Unit *cu, UBYTE start)
{
    if (cu->cu_Misc->Response[start] != 4) abort();
    packets++;
    return 1;
}
static void CD32_IntDisable(struct CD32Unit *, ULONG);
static struct CD32Unit *active;
static ULONG hardware_mask, pending_bit;
static unsigned disable_depth, irq_count, inject;
static int in_irq;
static void deliver_interrupt(void)
{
    if (disable_depth || in_irq || irq_count || !(hardware_mask & pending_bit))
        return;
    irq_count++;
    in_irq = 1;
    CD32_IntDisable(active, pending_bit);
    in_irq = 0;
}
static void Disable(void) { disable_depth++; }
static void Enable(void)
{
    if (!disable_depth) abort();
    disable_depth--;
    deliver_interrupt();
}
static void writel(ULONG value, ULONG address)
{
    if (address != AKIKO_CDINTENA) abort();
    /* Interrupt after the shadow update and argument evaluation, before
     * the hardware store. Disabled interrupts remain pending until Enable. */
    if (inject) {
        inject = 0;
        deliver_interrupt();
    }
    hardware_mask = value;
}

static unsigned wakeups, timer_starts, timer_ends, expire;
static UWORD armed;
static UWORD readw(ULONG address)
{
    if (address != AKIKO_CDPBX) abort();
    return armed;
}
static void cd32TimeoutStart(struct CD32Unit *cu, ULONG ms)
{
    if (!ms || ++timer_starts > 1) abort();
    cu->cu_CDBase->cb_TimerRequest.complete = 0;
}
static void cd32TimeoutEnd(struct CD32Unit *cu) { timer_ends++; }
static int CheckIO(struct IORequest *io) { return io->complete; }
static void Wait(ULONG mask)
{
    if (mask != SIGF_SINGLE || !(hardware_mask & AKIKO_CDINT_PBX) || ++wakeups > 2)
        abort();
    /* The first signal arrives before the sector. The next is either
     * an actual DMA completion or the timer expiring. */
    if (wakeups == 2) {
        if (expire)
            active->cu_CDBase->cb_TimerRequest.complete = 1;
        else
            armed &= ~(1u << 3);
    }
}
