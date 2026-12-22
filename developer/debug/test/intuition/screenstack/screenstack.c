/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Move screens over each other and check what the chipset displays. The
    test follows the Copper program selected for scan-out down to a raster
    line, and derives the screen and the row that are displayed there.
*/

#include <aros/debug.h>
#include <exec/memory.h>
#include <graphics/copper.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/modeid.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#define MAXSCREENS      4
#define NONE            (-1)

struct scanout
{
    UWORD colour;       /* background colour */
    UWORD start, stop;  /* vertical display window */
    UWORD loaded;       /* line on which the plane pointer was set */
    UWORD fmode;        /* fetch mode */
    UWORD mark;         /* last value written to colour 1 */
    ULONG plane;        /* first bitplane pointer */
    BOOL  clash;        /* pointer set while the previous window was open */
};

static struct Screen *screens[MAXSCREENS];
static ULONG firstplane[MAXSCREENS];
static BOOL marked[MAXSCREENS];     /* has the list made by marks() */
static UWORD origin;
static int count;
static ULONG checks, failures;
static CONST_STRPTR scenario;

static UWORD colour(int id)
{
    return 0x123 * (id + 1);
}

static void check(BOOL okay, CONST_STRPTR what, LONG value)
{
    checks++;
    if (!okay)
    {
        failures++;
        bug("SCREEN STACK FAIL: %s: %s (%ld)\n", scenario, what, (long)value);
    }
}

/* Run a Copper program up to the end of a raster line. */
static BOOL follow(const UWORD *cop, UWORD line, struct scanout *out)
{
    UWORD beam = 0, high = 0, start = 0, stop = 0, bplcon0 = 0, bplcon3 = 0;
    ULONG list = 0;
    unsigned int limit;

    out->colour = out->loaded = out->fmode = out->mark = 0;
    out->plane = 0;
    out->clash = FALSE;
    for (limit = 0; cop && limit < 4000; limit++)
    {
        UWORD first = cop[0], second = cop[1];

        cop += 2;
        if (first & 1)
        {
            UWORD mask = (second >> 8) | 0x80;

            if (first == 0xffff && second == 0xfffe)
                break;
            while ((beam & mask) < ((first >> 8) & mask))
                beam++;
            /* The Copper resumes on the next line after a WAIT for the end
             * of a line. */
            if ((first & second & 0xfe) >= 0xde)
                beam++;
            if (beam > line)
                break;
            continue;
        }
        switch (first & 0x1fe)
        {
        case 0x084: list = (list & 0xffff) | ((ULONG)second << 16); break;
        case 0x086: list = (list & 0xffff0000) | second; break;
        case 0x08a: cop = (const UWORD *)list; break;
        case 0x08e: start = second; high = 0; break;
        case 0x090: stop = second; high = 0; break;
        case 0x1e4: high = second; break;
        case 0x100: bplcon0 = second; break;
        case 0x1fc: out->fmode = second; break;
        case 0x106: bplcon3 = second; break;
        case 0x180:
            /* skip the low half of the AGA colours, and the other banks */
            if (!(bplcon3 & 0xe200))
                out->colour = second & 0xfff;
            break;
        case 0x182: out->mark = second; break;
        case 0x0e0:
        case 0x0e2:
            if (out->plane && beam >= out->start && beam < out->stop)
                out->clash = TRUE;
            if (first == 0x0e0)
                out->plane = (out->plane & 0xffff) | ((ULONG)second << 16);
            else
                out->plane = (out->plane & 0xffff0000) | second;
            out->loaded = beam;
            break;
        }
        out->start = start >> 8;
        out->stop = stop >> 8;
        if (high)
        {
            out->start |= (high & 7) << 8;
            out->stop |= high & 0x700;
        }
        else if (!(stop & 0x8000))
            out->stop |= 0x100;
    }
    return limit < 4000 && (bplcon0 & 0x7000) && line >= out->start && line < out->stop;
}

static ULONG standard(void)
{
    return (GfxBase->DisplayFlags & PAL) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;
}

/* A user Copper list that changes colour 1 every 18 lines. */
#define MARKS           10
#define MARKLINE(i)     ((i) * 18 + 5)

static struct UCopList *marks(void)
{
    struct UCopList *user = AllocMem(sizeof(*user), MEMF_PUBLIC | MEMF_CLEAR);
    int i;

    check(user != NULL, "allocate user Copper list", 0);
    if (!user)
        return NULL;
    CINIT(user, 32);
    for (i = 0; i < MARKS; i++)
    {
        CWAIT(user, MARKLINE(i), 0);
        CMove(user, (APTR)0x00dff182, i * 0x111);
        CBump(user);
    }
    CEND(user);
    return user;
}

static struct Screen *add_sized(ULONG mode, WORD top, WORD height, struct UCopList *user)
{
    struct Screen *screen;
    struct scanout out;
    UWORD rgb = colour(count), line;

    screen = OpenScreenTags(NULL, SA_Type, CUSTOMSCREEN,
        SA_DisplayID, standard() | mode, SA_Width, 320,
        SA_Height, height, SA_Top, top, SA_Depth, 2,
        SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    check(screen != NULL, "open screen", count);
    if (!screen)
        return NULL;
    SetRGB4(&screen->ViewPort, 0, rgb >> 8, (rgb >> 4) & 15, rgb & 15);
    if (user)
    {
        Forbid();
        screen->ViewPort.UCopIns = user;
        Permit();
        check(MakeScreen(screen) == 0 && RethinkDisplay() == 0, "attach user Copper list", count);
    }
    WaitTOF();
    WaitTOF();

    /* It is in front now: learn where its first row is, and is fetched from. */
    line = 44 + 150;
    check(follow(GfxBase->LOFlist, line, &out) && out.colour == rgb, "new screen is displayed", count);
    firstplane[count] = out.plane;
    if (!count)
        origin = out.start;
    marked[count] = user != NULL;
    screens[count++] = screen;
    return screen;
}

static struct Screen *add(ULONG mode, WORD top, struct UCopList *user)
{
    WORD height = (mode & LORESLACE_KEY) ? 400 : 200;

    if (mode & LORESSDBL_KEY)
        height = (GfxBase->DisplayFlags & PAL) ? 128 : 100;
    return add_sized(mode, top, height, user);
}

static void finish(void)
{
    while (count)
        CloseScreen(screens[--count]);
}

static void settle(void)
{
    /* The driver moves screens in the vertical blank. */
    WaitTOF();
    WaitTOF();
    WaitTOF();
}

static void move(int id, WORD lines)
{
    WORD top = screens[id]->TopEdge;

    MoveScreen(screens[id], 0, lines);
    check(screens[id]->TopEdge == top + lines, "MoveScreen reaches its position", screens[id]->TopEdge);
    settle();
}

/* Check that a screen, or none of ours, is displayed on a line of the view. */
static void shows_field(int id, UWORD line, BOOL shortfield)
{
    struct scanout out;
    BOOL open = follow(shortfield ? GfxBase->SHFlist : GfxBase->LOFlist, origin + line, &out);
    struct Screen *screen;
    ULONG mode, plane;
    WORD top, row, i;

    if (id == NONE)
    {
        int i;

        for (i = 0; i < count; i++)
            check(!open || out.colour != colour(i), "covered screen stays hidden, line", line);
        return;
    }
    screen = screens[id];
    /* Intuition sets LACE in every viewport of an interlaced View. */
    mode = GetVPModeID(&screen->ViewPort);
    top = screen->TopEdge;
    plane = firstplane[id];
    if (mode & LORESLACE_KEY)
    {
        top >>= 1;
        if (shortfield)
            plane += screen->RastPort.BitMap->BytesPerRow;
    }
    row = line - top;
    if (top < 0)
    {
        /* The rows above the display are skipped. */
        plane -= (LONG)top * screen->RastPort.BitMap->BytesPerRow;
        top = 0;
    }
    check(open && out.colour == colour(id), "expected screen is displayed, line", line);
    if (!open || out.colour != colour(id))
        return;
    check(out.start == origin + top, "display starts at the top edge, line", line);
    check(out.plane == plane, "display starts with the first visible row, line", line);
    check(!(out.fmode & 0x4000) == !(mode & LORESSDBL_KEY),
          "rows are repeated only in a scan-doubled mode, line", line);
    /* Pointers advance as soon as they are loaded in an open window. */
    check(!out.clash && out.loaded <= out.start, "previous display ended first, line", line);
    if (marked[id] && row >= MARKLINE(0))
    {
        for (i = 0; i + 1 < MARKS && row >= MARKLINE(i + 1); i++)
            ;
        check(out.mark == i * 0x111, "user Copper list reaches line", line);
    }
}

static void shows(int id, UWORD line)
{
    shows_field(id, line, FALSE);
    shows_field(id, line, TRUE);
}

/* Each pair is a screen and a line of the view that has to show it. */
#define SHOWS(...) \
do { \
    static const WORD pairs[] = { __VA_ARGS__ }; \
    unsigned int i; \
    for (i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i += 2) \
        shows(pairs[i], pairs[i + 1]); \
} while (0)

static void two_screens(void)
{
    scenario = "two screens";
    if (!add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 0, NULL))
        return;
    SHOWS(1, 0, 1, 190);
    move(1, 100);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(1, 20);
    SHOWS(0, 0, 0, 110, 1, 120, 1, 190);
    move(1, -80);
    SHOWS(0, 0, 0, 30, 1, 40, 1, 190);
    move(1, -40);
    SHOWS(1, 0, 1, 190);
    move(1, 150);
    SHOWS(0, 0, 0, 140, 1, 150, 1, 190);

    scenario = "rear screen moved behind the front one";
    move(0, 160);
    SHOWS(NONE, 100, 1, 150, 1, 190);
    move(0, -100);
    SHOWS(NONE, 30, 0, 60, 0, 140, 1, 150, 1, 190);
}

static void opened_lower(void)
{
    scenario = "screen opened lower";
    if (!add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 100, NULL))
        return;
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(1, 50);
    SHOWS(0, 0, 0, 140, 1, 150, 1, 190);
}

static void three_screens(void)
{
    scenario = "three screens";
    if (!add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 0, NULL))
        return;
    move(2, 150);
    SHOWS(1, 0, 1, 140, 2, 150, 2, 190);
    move(1, 60);
    SHOWS(0, 0, 0, 50, 1, 60, 1, 140, 2, 150, 2, 190);

    /* Cover both again. They have to return in the same order. */
    move(2, -150);
    SHOWS(2, 0, 2, 190);
    move(2, 150);
    SHOWS(0, 0, 0, 50, 1, 60, 1, 140, 2, 150, 2, 190);

    /* The middle one goes behind the front one and comes back. */
    move(1, 100);
    SHOWS(0, 0, 0, 140, 2, 150, 2, 190);
    move(1, -80);
    SHOWS(0, 0, 0, 70, 1, 80, 1, 140, 2, 150, 2, 190);

    /* Uncovered between two visible screens */
    move(1, 80);
    move(2, 30);
    SHOWS(0, 0, 0, 150, 1, 160, 1, 170, 2, 180, 2, 190);

    scenario = "two screens moved in one field";
    settle();
    Forbid();
    MoveScreen(screens[2], 0, -30);
    MoveScreen(screens[1], 0, -60);
    Permit();
    settle();
    SHOWS(0, 0, 0, 90, 1, 100, 1, 140, 2, 150, 2, 190);
}

static void covered_twice(void)
{
    scenario = "screen covered by two others";
    if (!add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 60, NULL) ||
        !add(LORES_KEY, 50, NULL) || !add(LORES_KEY, 0, NULL))
        return;
    move(3, 170);
    SHOWS(0, 0, 0, 40, 2, 50, 2, 60, 2, 160, 3, 170, 3, 190);
}

/* The part of the list that is displayed follows the front screen. */
static void behind_user_copper(ULONG frontmode)
{
    int shift = (frontmode & LORESLACE_KEY) ? 1 : 0;
    struct UCopList *user = marks();

    if (!user || !add(LORES_KEY, 0, user) || !add(frontmode, 0, NULL))
        return;
    move(1, 100 << shift);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(1, 50 << shift);
    SHOWS(0, 0, 0, 140, 1, 150, 1, 190);
    move(1, -(90 << shift));
    SHOWS(0, 0, 0, 50, 1, 60, 1, 190);
    check(RethinkDisplay() == 0, "compose the display again", 0);
    settle();
    SHOWS(0, 0, 0, 50, 1, 60, 1, 190);
}

static void user_copper(void)
{
    scenario = "user Copper list behind";
    behind_user_copper(LORES_KEY);
}

static void user_copper_interlaced(void)
{
    /* Both fields run the list of the screen that is not interlaced. */
    scenario = "user Copper list behind an interlaced screen";
    behind_user_copper(LORESLACE_KEY);
}

static void scrolled(void)
{
    struct UCopList *user = marks();

    /* A screen above the top of the display is scrolled, and still ends
     * where the one in front of it starts. */
    scenario = "covered screen scrolled";
    if (!user || !add_sized(LORES_KEY, 0, 400, user) || !add(LORES_KEY, 0, NULL))
        return;
    move(0, -40);
    SHOWS(1, 0, 1, 190);
    move(1, 100);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(0, -60);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(1, -60);
    SHOWS(0, 0, 0, 30, 1, 40, 1, 190);
    move(1, -40);
    SHOWS(1, 0, 1, 190);

    scenario = "both screens scrolled";
    finish();
    if (!add_sized(LORES_KEY, 0, 400, NULL) || !add_sized(LORES_KEY, 0, 400, NULL))
        return;
    move(0, -60);
    move(1, -30);
    SHOWS(1, 0, 1, 190);
    move(1, 130);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
}

static void interlaced(void)
{
    scenario = "interlaced screens";
    if (!add(LORESLACE_KEY, 0, NULL) || !add(LORESLACE_KEY, 200, NULL))
        return;
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    move(1, 40);
    SHOWS(0, 0, 0, 110, 1, 120, 1, 190);
    move(1, -240);
    SHOWS(1, 0, 1, 190);
    move(1, 200);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
}

static void rebuilt(void)
{
    UWORD line, last = (GfxBase->DisplayFlags & PAL) ? 308 : 258;

    /* The vertical blank must not use a Copper program that MakeScreen() is
     * still building, or that the next MakeScreen() replaces. Start at each
     * part of the field to meet it there. */
    scenario = "screen rebuilt after a move";
    if (!add(LORES_KEY, 0, NULL) || !add(LORES_KEY, 100, NULL))
        return;
    for (line = 4; line < last; line += 2)
    {
        WaitTOF();
        while (VBeamPos() < line)
            ;
        MoveScreen(screens[1], 0, (line & 2) ? -20 : 20);
        check(MakeScreen(screens[1]) == 0 && MakeScreen(screens[1]) == 0,
              "rebuild screen at line", line);
    }
    check(RethinkDisplay() == 0, "show rebuilt screen", 0);
    settle();
    SHOWS(0, 0, 0, 90, 1, 120, 1, 190);
}

static void scan_doubled(void)
{
    scenario = "scan-doubled screen behind";
    if (ModeNotAvailable(standard() | LORESSDBL_KEY))
    {
        check(!(GfxBase->ChipRevBits0 & GFXF_AA_LISA), "AGA has a scan-doubled mode", 0);
        return;
    }
    if (!add(LORESSDBL_KEY, 0, NULL) || !add(LORES_KEY, 0, NULL))
        return;
    SHOWS(1, 0, 1, 190);
    move(1, 100);
    SHOWS(0, 0, 0, 90, 1, 100, 1, 190);
    /* Cut the screen behind in the middle of a repeated row. */
    move(1, 21);
    SHOWS(0, 0, 0, 111, 1, 121, 1, 190);
    move(1, -121);
    SHOWS(1, 0, 1, 190);
    move(1, 150);
    SHOWS(0, 0, 0, 140, 1, 150, 1, 190);
}

int main(void)
{
    static void (* const scenarios[])(void) =
    {
        two_screens, opened_lower, three_screens, covered_twice, user_copper,
        user_copper_interlaced, scrolled, interlaced, rebuilt,
        scan_doubled    /* last, since it enables AGA */
    };
    unsigned int i, pass;

    /* AGA Copper programs are longer, and take more lines between screens. */
    for (pass = 0; pass < 2; pass++)
    {
        for (i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); i++)
        {
            scenarios[i]();
            finish();
        }
        SetChipRev(SETCHIPREV_BEST);
    }
    bug("SCREEN STACK TEST: %lu checks, %lu failures\n", (unsigned long)checks, (unsigned long)failures);
    return failures ? 20 : 0;
}
