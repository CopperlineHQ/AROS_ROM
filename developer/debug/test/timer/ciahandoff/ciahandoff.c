/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Run on an idle Amiga. A 1.x application can borrow CIAA timer A
    without stalling the microsecond requests used for floppy seeks.
*/
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/interrupts.h>
#include <hardware/cia.h>
#include <proto/cia.h>
#include <proto/dos.h>
#include <proto/exec.h>

static volatile ULONG calls;
static ULONG checks, failures;

static AROS_INTH1(on_timer, APTR, data)
{
    AROS_INTFUNC_INIT
    calls++;
    return FALSE;
    AROS_INTFUNC_EXIT
}

static void check(BOOL ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++failures;
        bug("CIA HANDOFF FAIL: %s\n", what);
    }
}

static void start(struct timerequest *req)
{
    req->tr_node.io_Command = TR_ADDREQUEST;
    req->tr_time.tv_secs = 0;
    req->tr_time.tv_micro = 60000;
    SendIO((struct IORequest *)req);
}

static void finish(struct timerequest *req, const char *what)
{
    struct IORequest *io = (struct IORequest *)req;

    /* Delay uses VBlank, so a lost CIA timer cannot hang the test. */
    Delay(8);
    if (!CheckIO(io))
        AbortIO(io);
    check(WaitIO(io) == 0, what);
}

int main(void)
{
    struct Library *ciaa = OpenResource("ciaa.resource");
    struct Library *ciab = OpenResource("ciab.resource");
    struct Interrupt client = {0}, other = {0}, spare = {0};
    struct MsgPort *port = CreateMsgPort();
    struct timerequest *req = port ? CreateIORequest(port, sizeof(*req)) : NULL;
    BOOL claimed, heldA, heldB;

    if (!ciaa || !ciab || !req ||
        OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *)req, 0)) {
        check(FALSE, "setup");
        goto done;
    }
    client.is_Node.ln_Type = NT_INTERRUPT;
    client.is_Node.ln_Name = "CIA handoff test";
    client.is_Code = (VOID_FUNC)on_timer;
    other = spare = client;

    /* Move a running request away from timer A, then back on release. */
    start(req);
    Delay(1);
    claimed = !AddICRVector(ciaa, CIAICRB_TA, &client);
    check(claimed, "borrow CIAA timer A");
    finish(req, "request in flight during claim");
    if (claimed) {
        SetICR(ciaa, 0x80 | (1 << CIAICRB_TA));
        Delay(2);
        check(calls == 1, "client receives its own interrupt");
        start(req);
        finish(req, "microsecond timer while borrowed");
        check(calls == 1, "system timer does not invoke client");
        start(req);
        Delay(1);
        RemICRVector(ciaa, CIAICRB_TA, &client);
        finish(req, "request in flight during release");
        check(AbleICR(ciaa, 0) & (1 << CIAICRB_TA), "timer A reclaimed");
    }

    /* Force the second choice on CIAB. Claim before the initial
     * software interrupt runs, so that interrupt has to move too. */
    heldB = !AddICRVector(ciab, CIAICRB_TB, &spare);
    check(heldB, "preferred backup released");
    Disable();
    start(req);
    claimed = !AddICRVector(ciaa, CIAICRB_TA, &client);
    Enable();
    check(claimed, "borrow with CIAB timer B occupied");
    finish(req, "pending interrupt transferred to alternate timer");
    if (claimed)
        RemICRVector(ciaa, CIAICRB_TA, &client);

    /* If both alternatives are occupied, the request must stay put. */
    heldA = !AddICRVector(ciab, CIAICRB_TA, &other);
    check(heldA, "alternate timer released");
    start(req);
    claimed = !AddICRVector(ciaa, CIAICRB_TA, &client);
    check(!claimed, "refuse claim with no spare timer");
    if (claimed)
        RemICRVector(ciaa, CIAICRB_TA, &client);
    finish(req, "queued request survives failed claim");
    if (heldA)
        RemICRVector(ciab, CIAICRB_TA, &other);
    if (heldB)
        RemICRVector(ciab, CIAICRB_TB, &spare);
    CloseDevice((struct IORequest *)req);
done:
    if (req)
        DeleteIORequest((struct IORequest *)req);
    if (port)
        DeleteMsgPort(port);
    bug("CIA HANDOFF TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
