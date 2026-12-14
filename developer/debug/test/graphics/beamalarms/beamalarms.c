/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Verify that graphics only consumes CIA-B alarm events while waiting
    for a beam-synchronized blit. Run on an idle native Amiga.
*/

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <graphics/gfxbase.h>
#include <hardware/blit.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <proto/cia.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#define ALARM (1 << 2)

struct GfxBase *GfxBase;
static struct Library *ciabBase;
static volatile UWORD alarmSeen;
static ULONG checks, failures;

static void check(BOOL okay, CONST_STRPTR what)
{
    checks++;
    if (!okay)
    {
        bug("BEAM ALARM FAIL: %s\n", what);
        failures++;
    }
}

/* A lower-priority EXTER server should still see a pending alarm if
 * graphics has no use for it. */
static AROS_INTH1(external, APTR, data)
{
    AROS_INTFUNC_INIT
    (void)data;
    alarmSeen |= SetICR(ciabBase, 0) & ALARM;
    return FALSE;
    AROS_INTFUNC_EXIT
}

static void idleAlarm(void)
{
    struct Interrupt irq = {0};
    volatile struct Custom *chip = (APTR)0xdff000;
    UWORD saved;

    irq.is_Node.ln_Type = NT_INTERRUPT;
    irq.is_Node.ln_Pri = -60;
    irq.is_Node.ln_Name = "CIA-B alarm test";
    irq.is_Code = (VOID_FUNC)external;
    Disable();
    saved = SetICR(ciabBase, ALARM);
    alarmSeen = 0;
    AddIntServer(INTB_EXTER, &irq);
    SetICR(ciabBase, 0x80 | ALARM);
    chip->intreq = INTF_SETCLR | INTF_EXTER;
    Enable();
    WaitTOF();
    Disable();
    RemIntServer(INTB_EXTER, &irq);
    SetICR(ciabBase, (saved & ALARM) ? 0x80 | ALARM : ALARM);
    Enable();
    check(alarmSeen != 0, "idle EXTER server sees alarm");
}

/* QBSBlit checks the Z flag for completion. */
volatile UWORD beamLine;
extern int sampleBeam(void);
asm ("sampleBeam:\n"
     "move.w 0xdff006,beamLine\n"
     "moveq #0,%d0\n"
     "rts\n");

static void beamBlit(WORD target)
{
    static struct bltnode node;
    ULONG i;

    node.function = sampleBeam;
    node.beamsync = target;
    beamLine = 0xffff;
    WaitTOF();
    QBSBlit(&node);
    for (i = 0; i < 4 && GfxBase->bsblthd; i++)
        WaitTOF();
    check(!GfxBase->bsblthd && beamLine != 0xffff, "beam queue drained");
    if (target == 160)
        check((beamLine >> 8) >= 160 && (beamLine >> 8) < 230,
              "callback reached the requested scanline before wrap");
    check(!(AbleICR(ciabBase, 0) & ALARM), "alarm disabled after blit");
}

int main(void)
{
    ciabBase = OpenResource("ciab.resource");
    GfxBase = (APTR)OpenLibrary("graphics.library", 0);
    if (!GfxBase || !ciabBase)
        return 20;

    check(!(AbleICR(ciabBase, 0) & ALARM), "alarm disabled when idle");
    idleAlarm();
    beamBlit(160);
    beamBlit(400); /* Wrap before reaching the target. */
    idleAlarm();
    CloseLibrary((APTR)GfxBase);
    bug("BEAM ALARM TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? 20 : 0;
}
