/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Exercise classic sprite allocation, DMA control words, data replacement
    and release. Leave the visible, changed and freed stages up for native
    frame/register capture so the actual hardware publication is checked too.
*/
#include <aros/debug.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/sprite.h>
#include <graphics/monitor.h>
#include <graphics/copper.h>
#include <exec/memory.h>
#include <intuition/preferences.h>

static ULONG failures;

static UWORD *dmastream(WORD channel)
{
    UWORD *cop = (UWORD *)GfxBase->copinit;
    ULONG ptr = 0, i;

    if (!cop)
        return NULL;
    for (i = 0; i < 46; i++, cop += 2)
    {
        if (cop[0] == 0x120 + channel * 4)
            ptr |= (ULONG)cop[1] << 16;
        if (cop[0] == 0x122 + channel * 4)
            ptr |= cop[1];
    }
    return (UWORD *)(IPTR)ptr;
}

static void check(BOOL okay, CONST_STRPTR what)
{
    if (!okay)
    {
        bug("CLASSIC SPRITES FAIL: %s\n", what);
        failures++;
    }
}

static void check_sprite_crop(void)
{
    struct BitMap source;
    struct RastPort rp;
    struct ExtSprite *sprite;
    struct TagItem tags[] = {
        {SPRITEA_XReplication, 1}, {SPRITEA_YReplication, 1},
        {SPRITEA_OutputHeight, 4}, {TAG_DONE, 0}
    };
    UBYTE rows[16][16] = {{0}};
    ULONG y;

    /* A 16-pixel image can have a much wider row stride. The rest of
     * each row belongs to the source, not to the sprite. */
    InitBitMap(&source, 1, 128, 16);
    source.Planes[0] = &rows[0][0];
    for (y = 0; y < 16; ++y)
    {
        rows[y][0] = y & 1 ? 0x01 : 0x80;
        rows[y][1] = 0x01;
        rows[y][2] = 0xff;
    }

    InitRastPort(&rp);
    sprite = AllocSpriteDataA(&source, NULL);
    check(sprite != NULL, "allocate default sprite from wide bitmap");
    if (sprite)
    {
        rp.BitMap = sprite->es_BitMap;
        check(sprite->es_wordwidth == 1 && sprite->es_SimpleSprite.height == 16,
              "default sprite keeps its requested dimensions");
        check(ReadPixel(&rp, 0, 0) == 1 && ReadPixel(&rp, 0, 1) == 0 &&
              ReadPixel(&rp, 7, 1) == 1 && ReadPixel(&rp, 15, 15) == 1,
              "wide bitmap uses the first 16 pixels of each source row");
        FreeSpriteData(sprite);
    }

    sprite = AllocSpriteDataA(&source, tags);
    check(sprite != NULL, "allocate cropped replicated sprite");
    if (sprite)
    {
        rp.BitMap = sprite->es_BitMap;
        check(sprite->es_SimpleSprite.height == 4 &&
              ReadPixel(&rp, 1, 1) == 1 && ReadPixel(&rp, 2, 1) == 0 &&
              ReadPixel(&rp, 0, 2) == 0 && ReadPixel(&rp, 14, 3) == 1 &&
              ReadPixel(&rp, 15, 3) == 1,
              "replicated pixels stop at sprite width and output height");
        FreeSpriteData(sprite);
    }

    /* A partial final repetition still occupies the last output row. */
    tags[2].ti_Data = 3;
    sprite = AllocSpriteDataA(&source, tags);
    check(sprite != NULL, "allocate odd-height replicated sprite");
    if (sprite)
    {
        rp.BitMap = sprite->es_BitMap;
        check(sprite->es_SimpleSprite.height == 3 &&
              ReadPixel(&rp, 1, 1) == 1 && ReadPixel(&rp, 14, 2) == 1,
              "last partial repetition is cropped to the output height");
        FreeSpriteData(sprite);
    }
}

static void check_planar_sprite(struct Screen *screen)
{
    struct ViewPort *vp = &screen->ViewPort;
    static UBYTE planes[2][32][40];
    struct BitMap source = {0};
    struct RastPort rp;
    struct ExtSprite *sprite;
    struct TagItem tags[] = {
        {SPRITEA_Width, 32}, {SPRITEA_OutputHeight, 32}, {TAG_DONE, 0}
    };
    ULONG i, start, fields, available, used;

    /* The Final Gate converts a 32 x 32 region of a 320-pixel bitmap
     * on every loading counter update. Time a batch to average out the
     * phase of the first vertical blank on a stock CD32. */
    InitBitMap(&source, 2, 320, 32);
    source.Planes[0] = &planes[0][0][0];
    source.Planes[1] = &planes[1][0][0];
    for (i = 0; i < 32; ++i)
    {
        planes[0][i][0] = 0x80;
        planes[0][i][1] = 0x01;
        planes[1][i][1] = 0x01;
        planes[1][i][2] = 0x80;
        planes[1][i][3] = i & 1 ? 0x01 : 0;
    }
    InitRastPort(&rp);
    available = AvailMem(MEMF_CHIP);
    start = GfxBase->VBCounter;
    for (i = 0; i < 4; ++i)
    {
        sprite = AllocSpriteDataA(&source, tags);
        check(sprite != NULL, "allocate 32-pixel planar sprite");
        if (!sprite)
            return;
        if (i != 3)
            FreeSpriteData(sprite);
    }
    fields = GfxBase->VBCounter - start;
    used = available - AvailMem(MEMF_CHIP);
    bug("CLASSIC SPRITES: one 32 x 32 sprite uses %lu Chip bytes\n", (unsigned long)used);
    check(used <= 512, "two-plane sprite fits in 512 bytes including its descriptors");
    bug("CLASSIC SPRITES: fields for four planar conversions = %lu\n", (unsigned long)fields);
    check(fields <= 12, "four planar conversions within twelve video fields");
    planes[0][0][0] = 0;
    rp.BitMap = sprite->es_BitMap;
    check(sprite->es_wordwidth == 2 && sprite->es_SimpleSprite.height == 32 &&
          ReadPixel(&rp, 0, 0) == 1 && ReadPixel(&rp, 15, 0) == 3 &&
          ReadPixel(&rp, 16, 0) == 2 && ReadPixel(&rp, 31, 30) == 0 &&
          ReadPixel(&rp, 31, 31) == 2, "planar pens across words and padded rows");
    if (SetChipRev(SETCHIPREV_AA) & GFXF_AA_LISA)
    {
        UWORD *data;
        start = GfxBase->VBCounter;
        for (i = 0; i < 4; ++i)
            check(ChangeExtSpriteA(vp, sprite, sprite, NULL) != 0, "install planar shape");
        fields = GfxBase->VBCounter - start;
        bug("CLASSIC SPRITES: fields for four shape changes = %lu\n", (unsigned long)fields);
        check(fields <= 8, "four planar shape changes within eight video fields");
        MoveSprite(vp, &sprite->es_SimpleSprite, 64, 12);
        WaitTOF();
        data = dmastream(0);
        check(data && data[4] == 0x8001 && data[5] == 0 &&
              data[6] == 1 && data[7] == 0x8000 && data[11] == 0x8001,
              "AGA 32-pixel fetch has four words per sprite row");

        {
            struct TagItem channel[] = {{GSTAG_SPRITE_NUM, 4}, {TAG_DONE, 0}};
            WORD slot = GetExtSpriteA(sprite, channel);

            check(slot == 4, "reserve numbered extended sprite");
            if (slot == 4)
            {
                UWORD *cursor = dmastream(0);
                check(ChangeExtSpriteA(vp, sprite, sprite, NULL) != 0,
                      "install numbered sprite");
                MoveSprite(vp, &sprite->es_SimpleSprite, 64, 12);
                WaitTOF();
                data = dmastream(4);
                check(data && data != cursor && dmastream(0) == cursor &&
                      data[4] == 0x8001 && data[7] == 0x8000,
                      "shape published on channel four independently of cursor");
                if (data)
                {
                    UWORD pos = data[0];
                    MoveSprite(vp, &sprite->es_SimpleSprite, 80, 14);
                    WaitTOF();
                    check(data[0] == pos + 0x208, "move numbered sprite on its own channel");
                    pos = data[0];
                    check(ChangeExtSpriteA(vp, sprite, sprite, NULL) != 0,
                          "replace numbered shape");
                    WaitTOF();
                    check(data[0] == pos, "shape change preserves numbered sprite position");
                }
                /* SetPointer must not shrink channel 4, and replacing
                 * channel 4 must not change the DMA stride under channel 0. */
                struct Window *win = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
                    WA_Borderless, TRUE, WA_Activate, TRUE, WA_Width, 100,
                    WA_Height, 50, TAG_DONE);
                UWORD *small = AllocMem(12 * sizeof(UWORD), MEMF_CHIP | MEMF_CLEAR);
                check(win && small, "mixed-width pointer setup");
                if (win && small) {
                    small[2] = 0x1234;
                    small[3] = 0x5678;
                    small[4] = 0x4321;
                    SetPointer(win, small, 4, 16, 0, 0);
                    WaitTOF();
                    check(((UWORD *)GfxBase->copinit)[15] == 4,
                          "narrow pointer keeps the wide sprite fetch");
                    check(ChangeExtSpriteA(vp, sprite, sprite, NULL), "reinstall wide sprite");
                    WaitTOF();
                    cursor = dmastream(0);
                    data = dmastream(4);
                    check(cursor && cursor[4] == 0x1234 && !cursor[5] &&
                          cursor[6] == 0x5678 && !cursor[7] && cursor[8] == 0x4321 &&
                          data && data[4] == 0x8001 && data[7] == 0x8000,
                          "pointer and numbered sprite share padded DMA rows");
                    ClearPointer(win);
                    WaitTOF();
                }
                FreeSprite(slot);
                if (win) CloseWindow(win);
                if (small) FreeMem(small, 12 * sizeof(UWORD));
            }
        }
    }
    FreeSpriteData(sprite);

    planes[0][0][0] = 0x80;
    InitBitMap(&source, 8, 16, 32);
    source.Planes[0] = NULL;
    source.Planes[1] = (PLANEPTR)-1;
    source.Planes[7] = &planes[0][0][0];
    sprite = AllocSpriteDataA(&source, tags);
    check(sprite != NULL, "allocate narrow planar sprite");
    if (sprite)
    {
        rp.BitMap = sprite->es_BitMap;
        check(ReadPixel(&rp, 0, 0) == 130 && ReadPixel(&rp, 1, 0) == 2 &&
              ReadPixel(&rp, 15, 0) == 130 && ReadPixel(&rp, 16, 0) == 0 &&
              ReadPixel(&rp, 31, 0) == 0, "constant planes and transparent right padding");
        FreeSpriteData(sprite);
    }
}

static void position(struct ViewPort *vp, struct SimpleSprite *s)
{
    struct View *view = GfxBase->ActiView;
    UWORD x = s->x + STANDARD_VIEW_X + (view ? view->DxOffset : 0);
    UWORD y = s->y + STANDARD_VIEW_Y + (view ? view->DyOffset : 0);
    UWORD stop = y + s->height;
    UWORD pos = (y << 8) | ((x >> 1) & 0xff);
    UWORD ctl = (stop << 8) | ((y & 0x100) >> 6) |
                ((stop & 0x100) >> 7) | (x & 1);

    check(s->posctldata[0] == pos, "DMA start coordinates");
    check((s->posctldata[1] & ~SPRITE_ATTACHED) == ctl, "DMA stop coordinates");
    check(GfxBase->SimpleSprites && GfxBase->SimpleSprites[s->num] == s,
          "native channel owns the current descriptor");
}

int main(void)
{
    struct Screen *screen = NULL;
    struct SimpleSprite left = {0}, right = {0}, bad = {0};
    UWORD *streams = NULL;
    UWORD *first, *second, *replacement;
    UBYTE reserved = GfxBase->SpriteReserved;
    WORD oldx, oldy;
    ULONG i;
    BOOL own2 = FALSE, own3 = FALSE;
    struct Preferences prefs;
    struct ExtSprite *cursor = NULL;
    struct Window *window = NULL;

    check_sprite_crop();
    GetPrefs(&prefs, sizeof(prefs));
    check(prefs.ViewInitX + prefs.ViewXOffset == STANDARD_VIEW_X &&
          prefs.ViewInitY + prefs.ViewYOffset == STANDARD_VIEW_Y,
          "legacy preferences report the native sprite origin");
    GetDefPrefs(&prefs, sizeof(prefs));
    check(prefs.ViewInitX == STANDARD_VIEW_X && prefs.ViewInitY == STANDARD_VIEW_Y,
          "default preferences expose the native beam origin");

    check(GetSprite(&bad, -2) == -1 && GetSprite(&bad, 8) == -1,
          "invalid allocations rejected");
    FreeSprite(-1);
    check(GfxBase->SpriteReserved == reserved, "invalid operations preserve reservations");
    streams = AllocMem(4 * 40, MEMF_CHIP | MEMF_CLEAR);
    if (!streams)
    {
        check(FALSE, "allocate sprite streams");
        goto end;
    }
    first = streams;
    second = streams + 20;
    replacement = streams + 40;
    for (i = 0; i < 8; i++)
    {
        first[2 + i * 2] = 0xffff;             /* Sprite pen 1. */
        second[3 + i * 2] = 0xffff;            /* Sprite pen 2. */
        replacement[2 + i * 2] = 0xffff;
        replacement[3 + i * 2] = 0xffff;       /* Sprite pen 3. */
    }
    left.posctldata = first;
    left.height = 8;
    right.posctldata = second;
    right.height = 8;
    own2 = GetSprite(&left, 2) == 2;
    own3 = GetSprite(&right, 3) == 3;
    check(own2 && own3, "reserve distinct hardware channels");
    if (!own2 || !own3)
        goto end;
    check(GetSprite(&bad, 2) == -1, "occupied channel rejected");
    screen = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 100,
        SA_Depth, 5, SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE,
        SA_ShowTitle, FALSE, TAG_DONE);
    if (!screen)
    {
        check(FALSE, "open sprite screen");
        goto end;
    }
    check_planar_sprite(screen);
    SetRGB4(&screen->ViewPort, 0, 0, 0, 0);
    SetRGB4(&screen->ViewPort, 21, 15, 0, 0);
    SetRGB4(&screen->ViewPort, 22, 0, 15, 0);
    SetRGB4(&screen->ViewPort, 23, 15, 15, 0);
    SetRGB4(&screen->ViewPort, 17, 0, 0, 15);
    MoveSprite(&screen->ViewPort, &left, 40, 20);
    MoveSprite(&screen->ViewPort, &right, 100, 40);
    position(&screen->ViewPort, &left);
    position(&screen->ViewPort, &right);
    check(first[2] == 0xffff && first[3] == 0, "DMA image remains caller-owned");
    WaitTOF();
    check(dmastream(2) == first && dmastream(3) == second,
          "copper publishes both caller-owned streams");
    {
        struct TagItem tags[] = {
            {SPRITEA_OldDataFormat, TRUE}, {SPRITEA_Width, 16},
            {SPRITEA_OutputHeight, 8}, {TAG_DONE, 0}
        };
        cursor = AllocSpriteDataA((struct BitMap *)first, tags);
        check(cursor != NULL, "allocate HIDD cursor alongside classic sprites");
        if (cursor)
        {
            UWORD *data;
            UWORD expected = ((60 + STANDARD_VIEW_Y) << 8) |
                             (((160 + STANDARD_VIEW_X) >> 1) & 0xff);

            check(ChangeExtSpriteA(&screen->ViewPort, cursor, cursor, NULL) != 0,
                  "install converted cursor shape");
            MoveSprite(&screen->ViewPort, &cursor->es_SimpleSprite, 160, 60);
            WaitTOF();
            data = dmastream(0);
            check(data && data[0] == expected,
                  "converted cursor still reaches its display position");
        }
    }
    bug("CLASSIC SPRITES VISIBLE: channel 2 stream %p, channel 3 stream %p\n", first, second);
    Delay(100);

    /* SetPointer has a different lifetime contract from AllocSpriteData:
     * a legacy Chip RAM pointer remains live until it is cleared. */
    window = OpenWindowTags(NULL, WA_CustomScreen, (IPTR)screen,
        WA_Left, 0, WA_Top, 0, WA_Width, 320, WA_Height, 100,
        WA_Borderless, TRUE, WA_Activate, TRUE, TAG_DONE);
    check(window != NULL, "open legacy pointer window");
    if (window)
    {
        UWORD *pointer = streams + 60;
        UWORD pos = (80 << 8) | (250 >> 1);

        for (i = 0; i < 8; i++)
            pointer[2 + i * 2] = 0xffff;
        SetPointer(window, pointer, 8, 16, 0, 0);
        Delay(3);
        check(dmastream(0) == pointer, "legacy Chip RAM cursor uses live DMA data");
        pointer[0] = pos;
        pointer[1] = 88 << 8;
        pointer[2] = 0;
        pointer[3] = 0xffff;
        WaitTOF();
        WaitTOF();
        check(pointer[0] == pos && dmastream(0) == pointer,
              "application cursor updates survive vertical blank");
        ClearPointer(window);
        Delay(3);
        check(dmastream(0) != pointer, "clear releases the borrowed cursor data");
        CloseWindow(window);
        window = NULL;
    }

    /* ChangeSprite must not add a ViewPort offset twice. */
    oldx = screen->ViewPort.DxOffset;
    oldy = screen->ViewPort.DyOffset;
    screen->ViewPort.DxOffset = 10;
    screen->ViewPort.DyOffset = 12;
    MoveSprite(&screen->ViewPort, &left, 40, 20);
    ChangeSprite(&screen->ViewPort, &left, replacement);
    check(left.x == 50 && left.y == 32, "replacement preserves logical position");
    position(&screen->ViewPort, &left);
    WaitTOF();
    check(dmastream(2) == replacement, "replacement reaches the hardware stream");
    screen->ViewPort.DxOffset = oldx;
    screen->ViewPort.DyOffset = oldy;
    MoveSprite(&screen->ViewPort, &left, 40, 20);
    bug("CLASSIC SPRITES CHANGED: channel 2 stream %p\n", replacement);
    Delay(50);
    FreeSprite(2);
    own2 = FALSE;
    check(!(GfxBase->SpriteReserved & 4) &&
          GfxBase->SimpleSprites && !GfxBase->SimpleSprites[2], "free unpublishes channel");
    bug("CLASSIC SPRITES FREED: channel 2\n");
    WaitTOF();
    check(dmastream(2) != replacement && dmastream(3) == second,
          "release hides one channel while preserving the other");
    Delay(50);
    own2 = GetSprite(&left, 2) == 2;
    check(own2, "freed channel can be reused");
end:
    if (window)
        CloseWindow(window);
    if (own2)
        FreeSprite(2);
    if (own3)
        FreeSprite(3);
    WaitTOF();
    if (screen)
        CloseScreen(screen);
    if (cursor)
        FreeSpriteData(cursor);
    if (streams)
        FreeMem(streams, 4 * 40);
    bug("CLASSIC SPRITES TEST: %lu failures\n", (unsigned long)failures);
    return failures ? 20 : 0;
}
