/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
static unsigned checks, failures;
static void check(int okay, const char *what)
{
    checks++;
    if (!okay) {
        if (failures < 8) fprintf(stderr, "INTMASK FAIL: %s\n", what);
        failures++;
    }
}
static ULONG mask(unsigned bits)
{
    return ((bits & 1) ? AKIKO_CDINT_RXDMA : 0) |
           ((bits & 2) ? AKIKO_CDINT_TXDMA : 0) |
           ((bits & 4) ? AKIKO_CDINT_PBX : 0) |
           ((bits & 8) ? (UINT32_C(1) << 31) : 0);
}
/* An abort can wake the unit task between the first byte interrupt and
 * the checksum interrupt. The driver must leave that packet intact. */
static void partial_response(UBYTE head, unsigned bytes)
{
    struct CD32Misc misc = {0};
    struct CD32Unit unit = {
        .cu_IntEnable = AKIKO_CDINT_RXDMA, .cu_RxHead = head,
        .cu_Misc = &misc, .cu_PlayRequest = &misc
    };
    active = &unit;
    hardware_mask = unit.cu_IntEnable;
    pending_bit = inject = packets = signals = 0;
    misc.Response[head] = 4;
    misc.Response[(UBYTE)(head + 1)] = 11;
    misc.Response[(UBYTE)(head + 2)] = 240;
    tail = head + bytes;
    comparator = head + 3;
    CD32_DrainAsyncResponse(&unit);
    CD32_ArmAsyncResponse(&unit);
    check(!unit.cu_PlayDone && !unit.cu_PlayError, "partial reply cannot fail playback");
    check(comparator == (UBYTE)(head + 3), "preserve in-flight receive window");

    /* Completion IRQ has disabled RXDMA. A new command must service
     * the pending packet before arming another header. */
    tail = head + 3;
    CD32_IntDisable(&unit, AKIKO_CDINT_RXDMA);
    CD32_ArmAsyncResponse(&unit);
    check(signals == 1 && !(hardware_mask & AKIKO_CDINT_RXDMA),
          "wake for an unread completion");
    CD32_DrainAsyncResponse(&unit);
    CD32_DrainAsyncResponse(&unit);
    check(packets == 1, "deliver complete response once");
    CD32_ArmAsyncResponse(&unit);
    check(comparator == (UBYTE)(tail + 1) && (hardware_mask & AKIKO_CDINT_RXDMA),
          "accept next header after draining");
}

int main(void)
{
    unsigned initial, change, source, enable, nested;
    for (initial = 0; initial < 16; initial++)
        for (change = 0; change < 16; change++)
            for (source = 0; source < 4; source++) {
                if (!(initial & (1u << source))) continue;
                for (enable = 0; enable < 2; enable++)
                    for (nested = 0; nested < 2; nested++) {
                        struct CD32Unit unit = {.cu_IntEnable = mask(initial)};
                        ULONG expected = enable ? mask(initial | change) :
                                                  mask(initial & ~change);
                        active = &unit;
                        hardware_mask = unit.cu_IntEnable;
                        pending_bit = mask(1u << source);
                        disable_depth = nested;
                        irq_count = 0;
                        in_irq = 0;
                        inject = 1;
                        if (enable) CD32_IntEnable(&unit, mask(change));
                        else CD32_IntDisable(&unit, mask(change));
                        check(disable_depth == nested, "preserve caller interrupt nesting");
                        if (nested) {
                            check(irq_count == 0, "outer Disable defers the interrupt");
                            Enable();
                        }
                        expected &= ~pending_bit;
                        check(unit.cu_IntEnable == expected, "retain task updates and interrupt acknowledgement");
                        check(hardware_mask == unit.cu_IntEnable, "hardware agrees with the software shadow");
                        check(!(hardware_mask & pending_bit), "acknowledged completion cannot keep IRQ2 asserted");
                    }
            }
#ifdef TEST_SECTOR_WAIT
    for (expire = 0; expire <= 1; ++expire) {
        struct FakeCDBase base = {0};
        struct CD32Unit unit = { .cu_CDBase = &base };
        active = &unit;
        wakeups = timer_starts = timer_ends = hardware_mask = inject = 0;
        armed = CD32_PBX_MASK;
        UWORD slots = CD32_WaitForSector(&unit);
        check(slots == (expire ? 0 : (1u << 3)), "ignore early wake and report data or timeout");
        check(wakeups == 2 && timer_starts == 1 && timer_ends == 1,
              "early wake does not shorten or extend the deadline");
        check(!hardware_mask && !unit.cu_IntEnable, "disarm PBX on both exits");
    }
#endif
    partial_response(197, 1);
    partial_response(255, 2);
    printf("INTMASK TEST: %u/%u pass, %u failures\n", checks - failures, checks, failures);
    return failures ? 20 : 0;
}
