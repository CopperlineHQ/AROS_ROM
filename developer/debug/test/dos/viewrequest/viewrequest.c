/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/asmcall.h>
#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

static volatile ULONG requests;
static ULONG failures;

/* Observe DOS asking Intuition for a modal dialog without blocking on
 * a window behind the test's own Copper display. Run on a test disk. */
AROS_UFH0(LONG, cancelRequest)
{
    AROS_USERFUNC_INIT
    requests++;
    return 0;
    AROS_USERFUNC_EXIT
}

static void probe(ULONG expected, CONST_STRPTR stage)
{
    APTR old;
    BPTR file;
    LONG err;

    requests = 0;
    old = SetFunction((struct Library *)IntuitionBase, -98 * LIB_VECTSIZE,
                      (APTR)cancelRequest);
    file = Open("ViewRequestMissing:Test", MODE_OLDFILE);
    err = IoErr();
    SetFunction((struct Library *)IntuitionBase, -98 * LIB_VECTSIZE, old);
    if (file)
        Close(file);
    if (file || err != ERROR_DEVICE_NOT_MOUNTED || requests != expected)
    {
        bug("VIEW REQUEST FAIL: %s, error %ld, requests %lu\n", stage, err, requests);
        failures++;
    }
}

int main(void)
{
    static const UWORD program[] = { 0x0100, 0x0200, 0xffff, 0xfffe };
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR parent = me->pr_WindowPtr;
    struct View view = {0}, *saved;
    struct ViewPort vp = {0};
    struct cprlist field = {0};
    struct Window *win = OpenWindowTags(NULL, WA_Activate, TRUE,
        WA_IDCMP, IDCMP_RAWKEY, WA_Width, 120, WA_Height, 40, TAG_DONE);

    if (!win)
        return RETURN_FAIL;
    field.start = AllocMem(sizeof(program), MEMF_CHIP);
    if (!field.start)
    {
        CloseWindow(win);
        return RETURN_FAIL;
    }
    memcpy(field.start, program, sizeof(program));
    field.MaxCount = 2;
    view.ViewPort = &vp;
    view.LOFCprList = &field;
    saved = GfxBase->ActiView;
    me->pr_WindowPtr = NULL;
    probe(1, "desktop");
    LoadView(&view);
    WaitTOF();
    WaitTOF();
    probe(0, "private display");
    /* A double-buffered caller can prepare its next field before the
     * disk access, while the previous field is still displayed. */
    field.start += 2;
    field.MaxCount = 1;
    probe(0, "next field prepared");
    field.start -= 2;
    field.MaxCount = 2;
    me->pr_WindowPtr = win;
    probe(1, "explicit window");
    LoadView(saved);
    WaitTOF();
    WaitTOF();
    me->pr_WindowPtr = NULL;
    probe(1, "restored desktop");
    me->pr_WindowPtr = parent;
    FreeMem(field.start, sizeof(program));
    CloseWindow(win);
    bug("VIEW REQUEST TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
