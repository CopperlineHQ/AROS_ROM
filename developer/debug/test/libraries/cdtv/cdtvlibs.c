/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Boot on CD32. Hold Right on gameport 1 briefly after JOYMOUSE READY. */
#include <aros/asmcall.h>
#include <aros/debug.h>
#include <aros/libcall.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <devices/timer.h>
#include <exec/interrupts.h>
#include <graphics/gfx.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

static ULONG checks, failures;
static volatile BOOL moved;

static void check(BOOL ok, CONST_STRPTR what)
{
    checks++;
    if (!ok) {
        bug("CDTVLIBS FAIL: %s\n", what);
        failures++;
    }
}

static AROS_UFH2(struct InputEvent *, observe,
    AROS_UFHA(struct InputEvent *, chain, A0),
    AROS_UFHA(APTR, unused, A1))
{
    AROS_USERFUNC_INIT
    for (struct InputEvent *e = chain; e; e = e->ie_NextEvent)
        if (e->ie_Class == IECLASS_RAWMOUSE && e->ie_SubClass == 1 &&
            e->ie_X > 0 && (e->ie_Qualifier & IEQUALIFIER_RELATIVEMOUSE))
            moved = TRUE;
    return chain;
    AROS_USERFUNC_EXIT
}

static void joystick(struct Library *lib, struct MsgPort *port)
{
    struct IOStdReq input = {0};
    struct Interrupt handler = {0};
    struct Message quit = {0};
    struct MsgPort *control;
    input.io_Message.mn_ReplyPort = port;
    input.io_Message.mn_Length = sizeof(input);
    if (OpenDevice("input.device", 0, (struct IORequest *)&input, 0)) {
        check(FALSE, "open input.device");
        return;
    }
    handler.is_Code = (APTR)observe;
    handler.is_Node.ln_Pri = 100;
    input.io_Data = &handler;
    input.io_Command = IND_ADDHANDLER;
    if (DoIO((struct IORequest *)&input)) {
        check(FALSE, "register observer");
        goto done;
    }
    for (int i = 0; i < 2; i++)
        check(AROS_LC0(LONG, InstallJoyMouse, struct Library *, lib, 44, PlayerPrefs),
              "install and reinstall JoyMouse");
    bug("JOYMOUSE READY\n");
    for (int i = 0; i < 150 && !moved; ++i)
        Delay(1);
    check(moved, "relative joystick motion delivered through input.device");
    input.io_Command = IND_REMHANDLER;
    DoIO((struct IORequest *)&input);
    quit.mn_ReplyPort = port;
    Forbid();
    control = FindPort("CDTV JoyMouse");
    if (control)
        PutMsg(control, &quit);
    Permit();
    if (control)
        WaitPort(port);
    check(control && GetMsg(port) == &quit && !FindPort("CDTV JoyMouse"),
          "one shutdown removes the forwarding task");
done:
    CloseDevice((struct IORequest *)&input);
}

static void player(struct Library *lib, struct MsgPort *port)
{
    UWORD prefs[7] = {0, 0, 0, 0, 0, 1, 0xcafe};
    struct timerequest timer = {0};
    struct IORequest *io = &timer.tr_node;
    struct Message other = {0};

    AROS_LC1(void, FillCDTVPrefs, AROS_LCA(UWORD *, prefs, A0),
             struct Library *, lib, 9, PlayerPrefs);
    check(prefs[0] == 129 && prefs[1] == 44 && prefs[2] == 2 &&
          prefs[3] == 0x7fff && prefs[4] == 7 && !prefs[5] && prefs[6] == 0xcafe,
          "PAL bookmark fills exactly twelve bytes");
    check(!AROS_LC0(LONG, PlayerPrefsReserved4, struct Library *, lib, 24, PlayerPrefs),
          "startup compatibility slot");
    io->io_Message.mn_ReplyPort = port;
    io->io_Message.mn_Length = sizeof(timer);
    if (OpenDevice("timer.device", UNIT_VBLANK, io, 0)) {
        check(FALSE, "open timer");
        return;
    }
#define WAIT_SAFE() AROS_LC1(LONG, SafeWaitIO, AROS_LCA(struct IORequest *, io, A0), \
                             struct Library *, lib, 15, PlayerPrefs)
    check(!WAIT_SAFE(), "unissued request");
    io->io_Command = TR_ADDREQUEST;
    timer.tr_time.tv_micro = 20000;
    SendIO(io);
    check(!WAIT_SAFE(), "wait for timer");
    PutMsg(port, &other);
    check(!WAIT_SAFE() && GetMsg(port) == &other && !GetMsg(port),
          "repeat wait leaves unrelated messages intact");
    io->io_Command = 0xffff;
    LONG result = AROS_LC1(LONG, SafeDoIO, AROS_LCA(struct IORequest *, io, A0),
                           struct Library *, lib, 43, PlayerPrefs);
    check(result < 0 && result == io->io_Error && WAIT_SAFE() == result &&
          !GetMsg(port), "synchronous error retained across wait");
    CloseDevice(io);
    joystick(lib, port);
}

static LONG decode(struct Library *lib, UBYTE *pic, struct BitMap *bm)
{
    return AROS_LC4(LONG, DecompBitMap, AROS_LCA(UBYTE *, pic, A0),
        AROS_LCA(UBYTE *, pic + 16, A1), AROS_LCA(struct BitMap *, bm, A2),
        AROS_LCA(UBYTE *, NULL, A3), struct Library *, lib, 15, DeBox);
}

/* Wrap a clear-plane block in LZ data. Two overlapping backwards copies
 * generate the leading zero bytes of the two length fields. */
static void nested(struct Library *lib, UBYTE *pic, struct BitMap *bm)
{
    static const UBYTE cleared[8] = {0};
    static const UBYTE wrapper[] = {
        0,1,0,0, 64,1,0,0, 0,0,0,8, 0,0,0,22,
        0,0,0,18, 255,0,1,0,0,0,3,0,0, 58,1,0,8,4,0,2,0,0
    };
    pic[15] = 48 + sizeof(wrapper);
    memcpy(pic + 64, wrapper, sizeof(wrapper));
    bm->Depth = 1;
    memset(bm->Planes[0], 0xaa, 8);
    check(!decode(lib, pic, bm) && !memcmp(bm->Planes[0], cleared, sizeof(cleared)),
          "expand nested LZ stream and clear plane");
    pic[64 + 16 + 4 + 10] = 12;
    check(decode(lib, pic, bm) == -2, "reject distance beyond LZ history");
}

static void pictures(struct Library *lib)
{
    /* Synthetic 16 x 4 picture. No disc or ROM data is needed. */
    UBYTE pic[] __attribute__((aligned(2))) = {
        0,1,0,1, 0,16,0,0, 0,0,0,64, 0,0,0,136,
        0,1,0,0, 0,0,0,0, 0,0,0,32, 0,0,0,32,
        0,0,0,32, 0,0,0,28, 0,0,0,0, 0,16,0,4,
        4,1,0,0, 2,0,0,0, 0,0,0,0, 0,0,15,255,
        0,1,0,0, 0,2,0,0, 0,0,0,8, 0,0,0,10,
        0,2,4,1,2,3,4,252,170,0,
        0,1,0,0, 0,2,1,0, 0,0,0,8, 0,0,0,6,
        0,2,0,4,252,85,
        0,1,0,0, 0,5,2,1, 0,0,0,8, 0,0,0,6,
        0,2,77,77,8,255,
        0,1,0,0, 0,3,3,3, 0,0,0,8, 0,0,0,2,
        0,0
    };
    UBYTE planes[4][9];
    struct BitMap bm = {0};
    ULONG *info = AROS_LC3(APTR, DecompBMInfo, AROS_LCA(APTR, NULL, A0),
        AROS_LCA(APTR, NULL, A1), AROS_LCA(UBYTE *, pic, A2),
        struct Library *, lib, 13, DeBox);
    check(info && info[0] == 32 && info[1] == (IPTR)(info + 7) && !info[2] &&
          info[3] == 0x00100004 && info[7] == 4095, "color map relocated in allocated info");
    if (info)
        AROS_LC1(void, FreeBMInfo, AROS_LCA(APTR, info, A0), struct Library *, lib, 14, DeBox);

    memset(planes, 0xcc, sizeof(planes));
    bm.BytesPerRow = 2;
    bm.Rows = 4;
    bm.Depth = 4;
    for (int i = 0; i < 4; ++i)
        bm.Planes[i] = planes[i];
    check(!decode(lib, pic, &bm), "decode with separate header");
    BOOL ok = TRUE;
    for (int i = 0; i < 8; ++i) {
        UBYTE a = (i & 1) ? 170 : 1 + i / 2;
        UBYTE b = (i & 1) ? 85 : a;
        if (planes[0][i] != a || planes[1][i] != b ||
            planes[2][i] != (255 - b) || planes[3][i])
            ok = FALSE;
    }
    check(ok, "column order, literals, repeats, reference, XOR and clear");
    pic[16 + 48 + 16 + 7] = 251;
    check(decode(lib, pic, &bm) == -2 && planes[0][8] == 0xcc,
          "oversized run rejected before overflow");
    nested(lib, pic, &bm);
    pic[15] = 49;
    check(decode(lib, pic, &bm) == -1, "truncated plane header");
    pic[3] = 0;
    check(decode(lib, pic, &bm) == -3, "reject non-picture");
}

int main(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct Library *lib = OpenLibrary("debox.library", 39);
    check(lib != NULL, "open debox.library");
    if (lib) {
        pictures(lib);
        CloseLibrary(lib);
    }
    lib = OpenLibrary("playerprefs.library", 40);
    check(lib != NULL && port, "open playerprefs.library");
    if (lib && port)
        player(lib, port);
    if (lib)
        CloseLibrary(lib);
    if (port)
        DeleteMsgPort(port);
    bug("CDTVLIBS TEST: %lu checks, %lu failures\n", checks, failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
