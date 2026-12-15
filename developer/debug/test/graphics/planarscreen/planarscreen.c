/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <aros/asmcall.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/modeid.h>
#include <hidd/gfx.h>
#include <hidd/hidd.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <exec/memory.h>
#include <utility/hooks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/oop.h>
#include <string.h>

static BOOL pixel_roundtrip(struct Screen *screen, ULONG pen)
{
    struct RastPort *rp = &screen->RastPort;
    SetAPen(rp, pen);
    return WritePixel(rp, 25, 30) == 0 && ReadPixel(rp, 25, 30) == pen;
}

static BOOL native_bitmap(struct BitMap *bitmap)
{
    return bitmap && (GetBitMapAttr(bitmap, BMA_FLAGS) & BMF_STANDARD) &&
           bitmap->Depth == 2;
}

static BOOL test_shared_pen_indices(struct Screen *screen)
{
    struct TagItem tags[] =
    {
        { BMATags_DisplayID, GetVPModeID(&screen->ViewPort) },
        { TAG_DONE, 0 }
    };
    struct BitMap *original = screen->RastPort.BitMap;
    struct BitMap *independent = AllocBitMap(32, 32, 2, BMF_CHECKVALUE | BMF_CLEAR,
                                           (struct BitMap *)tags);
    BOOL result = native_bitmap(original) && native_bitmap(independent) &&
                  IS_HIDD_BM(original) && IS_HIDD_BM(independent) &&
                  HIDD_BM_PIXTAB(original) && HIDD_BM_PIXTAB(original) == HIDD_BM_PIXTAB(independent) &&
                  HIDD_BM_COLMAP(original) && HIDD_BM_COLMAP(original) != HIDD_BM_COLMAP(independent);

    FreeBitMap(independent);
    return result && pixel_roundtrip(screen, 1);
}

static BOOL test_plain_color(struct Screen *screen)
{
    struct BitMap *source = screen->RastPort.BitMap;
    struct BitMap *target = AllocBitMap(8, 8, 16, BMF_CLEAR, NULL);
    BOOL correct = FALSE;

    if (target && IS_HIDD_BM(target))
    {
        OOP_MethodID methods = OOP_GetMethodID(IID_Hidd_BitMap, 0);
        OOP_Object *object = HIDD_BM_OBJ(target);
        HIDDT_Color red = {.red = 0xffff, .alpha = 0xffff};
        HIDDT_Color green = {.green = 0xffff, .alpha = 0xffff};
        struct pHidd_BitMap_MapColor map = {methods + moHidd_BitMap_MapColor, &red};
        HIDDT_Pixel expected = OOP_DoMethod(object, (OOP_Msg)&map);

        SetRGB32(&screen->ViewPort, 1, 0xffffffff, 0, 0);
        if (pixel_roundtrip(screen, 1))
        {
            BltBitMap(source, 25, 30, target, 1, 1, 1, 1, 0xc0, 0xff, NULL);
            WaitBlit();
            correct = expected && HIDD_BM_GetPixel_(methods, object, 1, 1) == expected;
            SetRGB32(&screen->ViewPort, 1, 0, 0xffffffff, 0);
            map.color = &green;
            expected = OOP_DoMethod(object, (OOP_Msg)&map);
            BltBitMap(source, 25, 30, target, 2, 1, 1, 1, 0xc0, 0xff, NULL);
            WaitBlit();
            correct &= expected && HIDD_BM_GetPixel_(methods, object, 2, 1) == expected;
            BltBitMap(target, 2, 1, source, 27, 30, 1, 1, 0xc0, 0xff, NULL);
            WaitBlit();
            correct &= ReadPixel(&screen->RastPort, 27, 30) == 1;
        }
    }

    FreeBitMap(target);
    return correct;
}

static BOOL test_failed_flip(struct Screen *screen)
{
    struct BitMap *original = screen->ViewPort.RasInfo->BitMap;
    struct BitMap invalid = *original;

    invalid.Depth = 0;
    ChangeVPBitMap(&screen->ViewPort, &invalid, NULL);
    WaitTOF();
    return screen->ViewPort.RasInfo->BitMap == original &&
           ReadPixel(&screen->RastPort, 25, 30) == 1;
}

static BOOL wait_message(struct MsgPort *port)
{
    unsigned int frame;

    for (frame = 0; frame < 50; ++frame)
    {
        if (GetMsg(port))
            return TRUE;
        WaitTOF();
    }
    return FALSE;
}

/* A flip the display cannot show fails as a whole: the screen keeps its
 * BitMap and no message arrives, so a retry cannot queue one twice. */
static BOOL test_failed_buffer_flip(struct Screen *screen)
{
    struct ViewPort *vp = &screen->ViewPort;
    struct BitMap *original = vp->RasInfo->BitMap;
    struct BitMap *drawn = screen->RastPort.BitMap;
    struct BitMap invalid = *original;
    struct MsgPort *port = CreateMsgPort();
    struct DBufInfo *db = port ? AllocDBufInfo(vp) : NULL;
    struct ScreenBuffer *rejected = NULL;
    BOOL direct = FALSE, intuition = FALSE;

    invalid.Depth = 0;
    if (db)
    {
        db->dbi_SafeMessage.mn_ReplyPort = port;
        db->dbi_DispMessage.mn_ReplyPort = port;
        ChangeVPBitMap(vp, &invalid, db);
        WaitTOF();
        WaitTOF();
        direct = vp->RasInfo->BitMap == original && !GetMsg(port);
        while (GetMsg(port))
            ;
        rejected = AllocScreenBuffer(screen, &invalid, 0);
    }
    if (rejected)
    {
        BOOL refused;

        rejected->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = port;
        rejected->sb_DBufInfo->dbi_DispMessage.mn_ReplyPort = port;
        refused = !ChangeScreenBuffer(screen, rejected);
        WaitTOF();
        WaitTOF();
        intuition = refused && vp->RasInfo->BitMap == original &&
            screen->RastPort.BitMap == drawn && !GetMsg(port) &&
            ReadPixel(&screen->RastPort, 25, 30) == 1;
        while (GetMsg(port))
            ;
        FreeScreenBuffer(screen, rejected);
    }
    if (db)
        FreeDBufInfo(db);
    DeleteMsgPort(port);
    bug("PLANAR SCREEN FAILED FLIP: ChangeVPBitMap %ld, ChangeScreenBuffer %ld\n",
        (LONG)direct, (LONG)intuition);
    return direct && intuition;
}

/* FreeScreenBuffer() must not wait for a restore that fails, nor free the
 * BitMap the display still shows. */
static BOOL test_failed_restore(struct Screen *screen)
{
    struct ScreenBuffer *original = AllocScreenBuffer(screen, NULL, SB_SCREEN_BITMAP);
    struct ScreenBuffer *other = AllocScreenBuffer(screen, NULL, SB_COPY_BITMAP);
    struct MsgPort *port = CreateMsgPort();
    struct BitMap *shown = NULL;
    BOOL flipped = FALSE, kept = FALSE, restored = FALSE;

    if (original && other && port)
    {
        other->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = port;
        original->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = port;
        flipped = ChangeScreenBuffer(screen, other) && wait_message(port);
    }
    if (flipped)
    {
        struct BitMap *own = original->sb_BitMap;
        UBYTE depth = own->Depth;
        ULONG plane, before;

        shown = other->sb_BitMap;
        plane = (ULONG)shown->BytesPerRow * shown->Rows;
        /* The screen's own BitMap is off the display now. Make the display
         * reject it, as when MakeVPort() runs out of memory. */
        own->Depth = 0;
        before = AvailMem(MEMF_CHIP);
        FreeScreenBuffer(screen, other);
        other = NULL;
        kept = AvailMem(MEMF_CHIP) < before + plane;
        own->Depth = depth;
        kept = kept && screen->ViewPort.RasInfo->BitMap == shown &&
            screen->RastPort.BitMap == shown;
        restored = ChangeScreenBuffer(screen, original) && wait_message(port);
    }
    /* FreeScreenBuffer() left the BitMap it could not take off the display. */
    if (kept && restored)
        FreeBitMap(shown);
    if (other)
        FreeScreenBuffer(screen, other);
    if (original)
        FreeScreenBuffer(screen, original);
    DeleteMsgPort(port);
    bug("PLANAR SCREEN FAILED RESTORE: flipped %ld, kept %ld, restored %ld\n",
        (LONG)flipped, (LONG)kept, (LONG)restored);
    return flipped && kept && restored;
}

static BOOL test_native_buffers(struct Screen *screen)
{
    struct ScreenBuffer *original = AllocScreenBuffer(screen, NULL, SB_SCREEN_BITMAP);
    struct ScreenBuffer *other = AllocScreenBuffer(screen, NULL, SB_COPY_BITMAP);
    BOOL result = FALSE;

    if (original && other && native_bitmap(original->sb_BitMap) &&
        native_bitmap(other->sb_BitMap))
    {
        if (ChangeScreenBuffer(screen, other))
        {
            unsigned int retry;
            WaitTOF();
            result = ReadPixel(&screen->RastPort, 25, 30) == 1 && pixel_roundtrip(screen, 2);
            for (retry = 0; retry < 8 && !ChangeScreenBuffer(screen, original); ++retry)
                WaitTOF();
            WaitTOF();
            result &= retry < 8 && pixel_roundtrip(screen, 1);
        }
    }

    if (other)
        FreeScreenBuffer(screen, other);
    if (original)
        FreeScreenBuffer(screen, original);
    return result;
}

static ULONG find_rtg_mode(void)
{
    ULONG mode = INVALID_ID;
    while ((mode = NextDisplayInfo(mode)) != INVALID_ID)
    {
        struct DimensionInfo dimensions;
        if (GetDisplayInfoData(NULL, (UBYTE *)&dimensions, sizeof(dimensions), DTAG_DIMS, mode) &&
            dimensions.MaxDepth > 8)
            break;
    }
    return mode;
}

static struct Window *open_test_window(struct Screen *screen)
{
    return OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
                          WA_Left, 80, WA_Top, 40, WA_Width, 32, WA_Height, 16,
                          WA_Borderless, TRUE, TAG_DONE);
}

static BOOL bring_forward(struct Window *window)
{
    unsigned int frame;

    ScreenToFront(window->WScreen);
    ActivateWindow(window);
    for (frame = 0; frame < 8; ++frame)
    {
        WaitTOF();
        if (IntuitionBase->ActiveScreen == window->WScreen)
            return TRUE;
    }
    return FALSE;
}

AROS_UFH3S(BOOL, count_software_driver,
    AROS_UFHA(struct Hook *, hook, A0),
    AROS_UFHA(OOP_Object *, driver, A2),
    AROS_UFHA(ULONG *, count, A1))
{
    AROS_USERFUNC_INIT
    if (strcmp(OOP_OCLASS(driver)->ClassNode.ln_Name, CLID_Hidd_Gfx) == 0)
        ++*count;
    return FALSE;
    AROS_USERFUNC_EXIT
}

static ULONG software_drivers(OOP_Object *root)
{
    struct Hook hook = { .h_Entry = (APTR)count_software_driver };
    ULONG count = 0;
    HW_EnumDrivers(root, &hook, &count);
    return count;
}

static BOOL test_diagonal(void)
{
    struct BitMap *bitmap = AllocBitMap(32, 16, 2, BMF_CLEAR, NULL);
    struct RastPort rp;
    BOOL correct = TRUE;

    if (!bitmap || IS_HIDD_BM(bitmap))
    {
        FreeBitMap(bitmap);
        return FALSE;
    }

    InitRastPort(&rp);
    rp.BitMap = bitmap;
    SetAPen(&rp, 1);
    SetBPen(&rp, 2);
    SetDrMd(&rp, JAM2);
    SetDrPt(&rp, 0xaaaa);
    Move(&rp, 1, 1);
    Draw(&rp, 13, 7);
    WaitBlit();
    for (UWORD y = 0; y < 16; ++y)
        for (UWORD x = 0; x < 32; ++x)
        {
            UWORD offset = y * bitmap->BytesPerRow + x / 8;
            UBYTE bit = 0x80 >> (x & 7);
            UBYTE pen = ((bitmap->Planes[0][offset] & bit) != 0) |
                        (((bitmap->Planes[1][offset] & bit) != 0) << 1);
            UBYTE expected = 0;
            if (x >= 1 && x <= 13 && y == 1 + x / 2)
                expected = x & 1 ? 1 : 2;
            correct &= pen == expected;
        }

    FreeBitMap(bitmap);
    return correct && rp.cp_x == 13 && rp.cp_y == 7;
}

/* Run as the first Startup-Sequence command on a stock 512+512 KiB Amiga.
 * The ordinary plain and RTG modes also run under expanded configurations. */
static BOOL test_cold_display(struct Screen *native)
{
    OOP_Object *root = OOP_NewObject(NULL, CLID_HW_Gfx, NULL);
    struct Window *window = native ? open_test_window(native) : NULL;
    UWORD *pointer = AllocMem(36 * sizeof(*pointer), MEMF_PUBLIC | MEMF_CLEAR);
    BOOL ready = root && window && pointer && !(TypeOfMem(pointer) & MEMF_CHIP);
    ULONG initial = root ? software_drivers(root) : -1;
    BOOL line = test_diagonal();
    ULONG retained = 0;

    if (ready && bring_forward(window))
    {
        for (UWORD i = 0; i < 8 && !(window->Flags & WFLG_WINDOWACTIVE); ++i)
            WaitTOF();
        pointer[2] = 0x8000;
        ULONG before = AvailMem(MEMF_ANY);
        SetPointer(window, pointer, 16, 16, -2, -3);
        WaitTOF();
        retained = before - AvailMem(MEMF_ANY);
        ready = window->PtrWidth == 16 && window->PtrHeight == 16 &&
            window->XOffset == -2 && window->YOffset == -3 &&
            retained > 0 && retained < 512;
        if (!ready)
            bug("PLANAR SCREEN COLD: active %ld, pointer dimensions %ldx%ld, hotspot %ld,%ld\n",
                (LONG)((window->Flags & WFLG_WINDOWACTIVE) != 0),
                (LONG)window->PtrWidth, (LONG)window->PtrHeight,
                (LONG)window->XOffset, (LONG)window->YOffset);
        ClearPointer(window);
        WaitTOF();
    }
    else
        ready = FALSE;

    ULONG after_native = root ? software_drivers(root) : -1;
    struct BitMap *software = AllocBitMap(8, 8, 16, BMF_CLEAR, NULL);
    ULONG after_software = root ? software_drivers(root) : -1;
    BOOL fallback = software && IS_HIDD_BM(software) &&
                    GetBitMapAttr(software, BMA_DEPTH) >= 16;

    bug("PLANAR SCREEN COLD: software drivers %lu/%lu/%lu, line %ld, pointer %ld (%lu bytes), fallback %ld\n",
        initial, after_native, after_software, (LONG)line, (LONG)ready, retained, (LONG)fallback);
    FreeBitMap(software);
    if (window)
        CloseWindow(window);
    if (pointer)
        FreeMem(pointer, 36 * sizeof(*pointer));
    if (root)
        OOP_DisposeObject(root);
    return initial == 0 && after_native == 0 && after_software == 1 && line && ready && fallback;
}

static BOOL test_rtg(struct Screen *native)
{
    struct Library *card = NULL, *driver = NULL;
    struct Screen *rtg = NULL;
    struct Window *native_window = NULL, *rtg_window = NULL;
    struct BitMap *friend = NULL;
    ULONG mode, error = 0;
    BPTR libs = Lock("RunProg:Libs", ACCESS_READ);
    BPTR extra = DupLock(libs);
    BOOL result = FALSE;
    struct DosList *assigns = LockDosList(LDF_ASSIGNS | LDF_READ);
    BOOL has_libs = FindDosEntry(assigns, "LIBS", LDF_ASSIGNS) != NULL;
    UnLockDosList(LDF_ASSIGNS | LDF_READ);

    if (!extra || !(has_libs ? AssignAdd("LIBS", extra) : AssignLock("LIBS", extra)))
    {
        bug("PLANAR SCREEN: could not add fixture to LIBS (%ld)\n", (LONG)IoErr());
        UnLock(extra);
        UnLock(libs);
        return FALSE;
    }
    card = OpenLibrary("RunProg:Libs/Picasso96/PicassoII.card", 0);
    if (!card)
    {
        bug("PLANAR SCREEN: PicassoII.card could not be opened (%ld)\n", (LONG)IoErr());
        goto cleanup;
    }
    driver = OpenLibrary("p96gfx.hidd", 0);
    if (!driver)
    {
        bug("PLANAR SCREEN: p96gfx.hidd could not be opened (%ld)\n", (LONG)IoErr());
        goto cleanup;
    }
    mode = find_rtg_mode();

    if (mode != INVALID_ID)
        rtg = OpenScreenTags(NULL, SA_DisplayID, mode, SA_ErrorCode, (IPTR)&error,
                             SA_Title, (IPTR)"RTG friend test", TAG_DONE);
    if (!rtg)
        bug("PLANAR SCREEN: RTG screen mode %lx failed (%ld)\n", mode, error);
    else
        bug("PLANAR SCREEN: requested RTG mode %lx, opened %lx\n", mode, GetVPModeID(&rtg->ViewPort));
    if (rtg && GetVPModeID(&rtg->ViewPort) == mode)
    {
        struct BitMap *bitmap = rtg->RastPort.BitMap;
        ULONG depth = GetBitMapAttr(bitmap, BMA_DEPTH);
        native_window = open_test_window(native);
        rtg_window = open_test_window(rtg);
        friend = AllocBitMap(32, 32, depth, BMF_CLEAR, bitmap);
        bug("PLANAR SCREEN: RTG depth %ld, friend depth %ld, friend flags %lx\n",
            depth, friend ? GetBitMapAttr(friend, BMA_DEPTH) : 0,
            friend ? GetBitMapAttr(friend, BMA_FLAGS) : 0);
        if (native_window && rtg_window && depth > 8 &&
            friend && GetBitMapAttr(friend, BMA_DEPTH) == depth &&
            IS_HIDD_BM(bitmap) && IS_HIDD_BM(friend) &&
            HIDD_BM_DRVDATA(bitmap) == HIDD_BM_DRVDATA(friend) &&
            !(GetBitMapAttr(friend, BMA_FLAGS) & BMF_STANDARD))
        {
            OOP_MethodID methods = OOP_GetMethodID(IID_Hidd_BitMap, 0);
            OOP_Object *src = HIDD_BM_OBJ(friend);
            OOP_Object *dst = HIDD_BM_OBJ(bitmap);
            const HIDDT_Pixel pixel = 0x6a55;
            HIDDT_Color red = { .red = 0xffff, .alpha = 0xffff };
            struct pHidd_BitMap_MapColor map = { methods + moHidd_BitMap_MapColor, &red };
            HIDDT_Pixel expected = OOP_DoMethod(dst, (OOP_Msg)&map);

            SetRGB32(&native->ViewPort, 1, 0xffffffff, 0, 0);
            SetRGB32(&rtg->ViewPort, 1, 0, 0xffffffff, 0);

            if (bring_forward(native_window) && bring_forward(rtg_window))
            {
                HIDD_BM_PutPixel_(methods, src, 0, 0, pixel);
                HIDD_BM_PutPixel_(methods, dst, 25, 30, 0);
                if (HIDD_BM_GetPixel_(methods, src, 0, 0) == pixel &&
                    HIDD_BM_GetPixel_(methods, dst, 25, 30) == 0)
                {
                    BltBitMap(friend, 0, 0, bitmap, 25, 30, 1, 1, 0xc0, 0xff, NULL);
                    WaitBlit();
                    result = HIDD_BM_GetPixel_(methods, dst, 25, 30) == pixel;
                }
                BltBitMap(native->RastPort.BitMap, 25, 30, bitmap, 26, 30, 1, 1, 0xc0, 0xff, NULL);
                WaitBlit();
                HIDDT_Pixel copied = HIDD_BM_GetPixel_(methods, dst, 26, 30);
                bug("PLANAR SCREEN: native red pixel copied as %lx, expected %lx\n", copied, expected);
                result &= expected != 0 && copied == expected;
            }
            result &= bring_forward(native_window) && pixel_roundtrip(native, 3);
        }
    }

cleanup:
    if (rtg_window)
        CloseWindow(rtg_window);
    if (native_window)
        CloseWindow(native_window);
    if (friend)
        FreeBitMap(friend);
    if (rtg)
        CloseScreen(rtg);
    CloseLibrary(driver);
    CloseLibrary(card);
    RemAssignList("LIBS", libs);
    UnLock(libs);
    return result;
}

int main(int argc, char **argv)
{
    BOOL require_rtg = argc > 1 && !strcmp(argv[1], "rtg");
    BOOL cold = argc > 1 && !strcmp(argv[1], "cold");
    BOOL require_plain = cold || (argc > 1 && !strcmp(argv[1], "plain"));
    ULONG mode = (GfxBase->DisplayFlags & NTSC) ? NTSC_MONITOR_ID : PAL_MONITOR_ID;
    struct Screen *native = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Type, WBENCHSCREEN,
        SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, (IPTR)"Native planar test", TAG_DONE);
    BOOL residency = !cold || test_cold_display(native);
    BOOL drawing = native && pixel_roundtrip(native, 1);
    BOOL shared = drawing && (require_plain ?
        (native_bitmap(native->RastPort.BitMap) && !IS_HIDD_BM(native->RastPort.BitMap)) :
        test_shared_pen_indices(native));
    BOOL color = !require_plain || (drawing && test_plain_color(native));
    BOOL failed_flip = TRUE;
    if (require_plain && shared)
    {
        /* Run every case, in order, so the log shows each result. */
        failed_flip = test_failed_flip(native);
        failed_flip = test_failed_buffer_flip(native) && failed_flip;
        failed_flip = test_failed_restore(native) && failed_flip;
    }
    BOOL buffers = drawing && test_native_buffers(native);
    BOOL rtg = !require_rtg || (drawing && test_rtg(native));

    if (native)
        CloseScreen(native);
    bug("PLANAR SCREEN TEST: drawing %ld, storage %ld, palette %ld, buffers %ld, rejected flip %ld, RTG %ld\n",
        (LONG)drawing, (LONG)shared, (LONG)color, (LONG)buffers, (LONG)failed_flip, (LONG)rtg);
    return residency && drawing && shared && color && buffers && failed_flip && rtg ?
        RETURN_OK : RETURN_FAIL;
}
