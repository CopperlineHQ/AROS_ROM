/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Amiga chipset mode catalog and compatibility timing objects.
*/

#include <exec/memory.h>
#include <exec/rawfmt.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <hidd/gfx.h>
#include <proto/exec.h>
#include <proto/oop.h>
#include <proto/utility.h>
#include <string.h>

#include "amigavideo_hidd.h"
#include "amigavideo_bitmap.h"
#include "amigavideo_modes.h"

/* positions of the tags in a pixel format tag list */
enum {
    PFT_RedShift, PFT_GreenShift, PFT_BlueShift, PFT_AlphaShift,
    PFT_RedMask, PFT_GreenMask, PFT_BlueMask, PFT_AlphaMask,
    PFT_CLUTMask, PFT_CLUTShift, PFT_ColorModel, PFT_Depth,
    PFT_BytesPerPixel, PFT_BitsPerPixel, PFT_StdPixFmt, PFT_BitMapType,
    NUMPFTAGS
};

#define PFTAG(x) [PFT_ ## x] = aoHidd_PixFmt_ ## x
static const UBYTE pftagoffs[NUMPFTAGS] = {
    PFTAG(RedShift), PFTAG(GreenShift), PFTAG(BlueShift), PFTAG(AlphaShift),
    PFTAG(RedMask), PFTAG(GreenMask), PFTAG(BlueMask), PFTAG(AlphaMask),
    PFTAG(CLUTMask), PFTAG(CLUTShift), PFTAG(ColorModel), PFTAG(Depth),
    PFTAG(BytesPerPixel), PFTAG(BitsPerPixel), PFTAG(StdPixFmt),
    PFTAG(BitMapType)
};

/*
 * The values, in the order of the enum above. A colour mask slot holds the
 * top byte of the mask as it is before the component is shifted into place
 * (0xFF: 8 bits per gun, 0xF0: 4 bits per gun); addpftags() shifts it down
 * by the component's shift, which is counted from bit 31.
 */
static const UBYTE pfvals_aga[NUMPFTAGS] = {
    8, 16, 24, 0,
    0xFF, 0xFF, 0xFF, 0x00,
    0xFF, 0, vHidd_ColorModel_Palette, 8,
    1, 8, vHidd_StdPixFmt_Plane, vHidd_BitMapType_Planar
};
static const UBYTE pfvals_ecs[NUMPFTAGS] = {
    20, 24, 28, 0,
    0xF0, 0xF0, 0xF0, 0x00,
    0x1F, 0, vHidd_ColorModel_Palette, 5,
    1, 5, vHidd_StdPixFmt_Plane, vHidd_BitMapType_Planar
};
_Static_assert(vHidd_ColorModel_Palette < 256 && vHidd_StdPixFmt_Plane < 256 &&
               vHidd_BitMapType_Planar < 256, "pixel format values must fit a byte");
_Static_assert(PFT_RedMask - PFT_RedShift == 4 && PFT_AlphaMask - PFT_AlphaShift == 4,
               "each mask must sit four slots after its shift");

/* one pixel format tag list; depth replaces the table's Depth/BitsPerPixel */
static void MakePixelFormatTags(struct amigavideo_staticdata *csd,
    struct TagItem *tags, const UBYTE *vals, UBYTE depth)
{
    UBYTE i;

    for (i = 0; i < NUMPFTAGS; i++) {
        ULONG v = vals[i];
        if (i >= PFT_RedMask && i <= PFT_AlphaMask)
            v = (v << 24) >> vals[i - (PFT_RedMask - PFT_RedShift)];
        tags[i] = (struct TagItem){ __IHidd_PixFmt + pftagoffs[i], v };
    }
    tags[PFT_Depth].ti_Data = depth;
    tags[PFT_BitsPerPixel].ti_Data = depth;
    tags[NUMPFTAGS] = (struct TagItem){ TAG_DONE, 0 };
}

static UBYTE Resolution(ULONG mode)
{
    if ((mode & SUPER_KEY) == SUPER_KEY)
        return 2;
    return (mode & HIRES_KEY) != 0;
}

static OOP_Object *PixelFormat(struct amigavideo_staticdata *csd, ULONG mode)
{
    UBYTE index;

    if (csd->aga)
        index = (mode & EXTRAHALFBRITE_KEY) != 0;
    else
        index = (mode & SPECIAL_MODE_MASK) ? 3 : Resolution(mode);
    return csd->native_pixfmts[index];
}

static void ModeName(ULONG mode, char *name)
{
    const char *standard = (mode & MONITOR_ID_MASK) == PAL_MONITOR_ID ? "PAL" : "NTSC";
    BOOL special = (mode & SPECIAL_MODE_MASK) != 0;
    static const char *const resolution[][3] = {
        { "Low Res", "High Res", "Super-High Res" },
        { "LowRes", "HighRes", "SuperHighRes" }
    };
    const char *variant = (mode & HAM_KEY) ? " HAM" :
        (mode & EXTRAHALFBRITE_KEY) ? " EHB" : "";
    const char *suffix = (mode & LORESSDBL_KEY) ? " Scan Doubled" :
        !(mode & LORESLACE_KEY) ? "" :
        special ? " Interlace" : " Laced";
    IPTR args[] = { (IPTR)standard, (IPTR)resolution[special][Resolution(mode)],
                    (IPTR)variant, (IPTR)suffix };

    RawDoFmt("%s:%s%s%s", (RAWARG)args, RAWFMTFUNC_STRING, name);
}

static void ModeGeometry(struct amigavideo_staticdata *csd, ULONG mode,
                         struct HIDD_FixedModeInfo *info)
{
    static const ULONG clocks[] = {
        1000000000 / 140, 1000000000 / 70, 1000000000 / 35
    };
    UBYTE res = Resolution(mode);
    BOOL pal = (mode & MONITOR_ID_MASK) == PAL_MONITOR_ID;
    BOOL lace = (mode & LORESLACE_KEY) != 0;

    info->width = REZ_X_MIN << res;
    info->height = (REZ_Y_MIN + (pal ? REZ_PAL_LINES : 0)) << lace;
    info->max_display_width = (REZ_X_MIN + 48) << res;
    info->max_display_height = (pal ?
        STANDARD_PAL_ROWS - MIN_PAL_ROW : STANDARD_NTSC_ROWS - MIN_NTSC_ROW) << lace;
    if (mode & LORESSDBL_KEY)
    {
        info->height /= 2;
        info->max_display_height /= 2;
    }
    info->min_raster_width = 16 << res;
    info->min_raster_height = 1;
    info->max_raster_width = (csd->aga || csd->ecs_agnus) ? 16384 : 1008;
    info->max_raster_height = info->max_raster_width;
    info->pixel_clock = clocks[res];
    info->pixel_format = PixelFormat(csd, mode);
}

static struct NativeChipsetMode *FindMode(struct amigavideo_staticdata *csd, HIDDT_ModeID id)
{
    for (UWORD i = 0; i < csd->native_mode_count; ++i)
        if (csd->native_modes[i].modeid == id)
            return &csd->native_modes[i];
    return NULL;
}

/* The native mode catalog owns only the compatibility timing objects that
 * someone has asked to see. These objects also publish their MonitorSpec. */
static OOP_Object *GetSync(struct amigavideo_staticdata *csd, struct NativeChipsetMode *entry)
{
    struct Library *OOPBase = csd->cs_OOPBase;
    OOP_MethodID HiddDMEnumBase = csd->cs_HiddDMEnumBase;
    OOP_Object *sync;

    ObtainSemaphore(&csd->mode_lock);
    if (!entry->sync)
    {
        struct HIDD_FixedModeInfo info;
        ULONG id = entry->modeid;
        char name[sizeof(info.name)];

        ModeGeometry(csd, id, &info);
        ModeName(id, name);
        struct TagItem tags[] = {
            { aHidd_Sync_Description, (IPTR)name },
            { aHidd_Sync_HDisp, info.width },
            { aHidd_Sync_VDisp, info.height },
            { aHidd_Sync_HDispMax, info.max_display_width },
            { aHidd_Sync_VDispMax, info.max_display_height },
            { aHidd_Sync_HMin, info.min_raster_width },
            { aHidd_Sync_VMin, info.min_raster_height },
            { aHidd_Sync_HMax, info.max_raster_width },
            { aHidd_Sync_VMax, info.max_raster_height },
            { aHidd_Sync_Flags, (id & LORESLACE_KEY) ? vHidd_Sync_Interlaced :
                                (id & LORESSDBL_KEY) ? vHidd_Sync_DblScan : 0 },
            { aHidd_Sync_PixelClock, info.pixel_clock },
            { aHidd_Sync_VSyncStart, STANDARD_VBSTRT },
            { aHidd_Sync_VSyncEnd, STANDARD_VBSTOP },
            { aHidd_Sync_VTotal, (id & MONITOR_ID_MASK) == PAL_MONITOR_ID ?
                                  STANDARD_PAL_ROWS : STANDARD_NTSC_ROWS },
            { aHidd_Sync_HSyncStart, STANDARD_HBSTRT },
            { aHidd_Sync_HSyncEnd, STANDARD_HBSTOP },
            { aHidd_Sync_HTotal, info.pixel_clock / (100000000 / STANDARD_COLORCLOCKS / 28) },
            { TAG_DONE, 0 }
        };
        entry->sync = HIDD_DMEnum_CreateSync(csd->dmenum, tags);
    }
    sync = entry->sync;
    ReleaseSemaphore(&csd->mode_lock);
    return sync;
}

BOOL AmigaVideo_InitModes(struct amigavideo_staticdata *csd)
{
    struct GfxBase *GfxBase = (struct GfxBase *)csd->cs_GfxBase;
    OOP_MethodID HiddDMEnumBase = csd->cs_HiddDMEnumBase;
    static const UBYTE depths[] = { 5, 4, 2, 6 };
    static const ULONG resolutions[] = { LORES_KEY, HIRES_KEY, SUPER_KEY };
    UBYTE resolution_count = (csd->aga || csd->ecs_denise) ? 3 : 2;
    UWORD modes_per_timing = csd->aga ? 9 : 2 + resolution_count;
#ifdef USE_ALIEN_DISPLAYMODES
    UBYTE timing_count = 4;
#else
    UBYTE timing_count = 2;
#endif
    UWORD count = modes_per_timing * timing_count;
    struct NativeChipsetMode *mode;

    /* One AGA low-resolution scan-doubled mode per video standard. */
    if (csd->aga)
        count += timing_count / 2;

    InitSemaphore(&csd->mode_lock);
    for (UBYTE i = 0; i < (csd->aga ? 2 : 4); ++i)
    {
        struct TagItem tags[NUMPFTAGS + 1];
        MakePixelFormatTags(csd, tags, csd->aga ? pfvals_aga : pfvals_ecs,
                            csd->aga ? (i == 0 ? 8 : 6) : depths[i]);
        csd->native_pixfmts[i] = HIDD_DMEnum_RegisterPixFmt(csd->dmenum, tags);
        if (!csd->native_pixfmts[i])
            return FALSE;
    }

    mode = AllocVec(count * sizeof(*mode), MEMF_PUBLIC | MEMF_CLEAR);
    if (!mode)
        return FALSE;
    csd->native_modes = mode;

    for (UBYTE timing = 0; timing < 4; ++timing)
    {
        ULONG standard = (timing & 1) ? PAL_MONITOR_ID : NTSC_MONITOR_ID;
        ULONG lace = (timing & 2) ? LORESLACE_KEY : 0;

        if (timing_count == 2 && ((standard == NTSC_MONITOR_ID) != ((GfxBase->DisplayFlags & NTSC) != 0)))
            continue;
        for (UBYTE res = 0; res < resolution_count; ++res)
        {
            ULONG id = standard | lace | resolutions[res];
            (mode++)->modeid = id;
            if (res == 0 || csd->aga)
            {
                (mode++)->modeid = id | EXTRAHALFBRITE_KEY;
                (mode++)->modeid = id | HAM_KEY;
            }
        }
        if (csd->aga && !lace)
            (mode++)->modeid = standard | LORESSDBL_KEY;
    }
    csd->native_mode_count = count;
    return TRUE;
}

void AmigaVideo_FreeModes(struct amigavideo_staticdata *csd)
{
    struct Library *OOPBase = csd->cs_OOPBase;

    for (UWORD i = 0; i < csd->native_mode_count; ++i)
        if (csd->native_modes[i].sync)
            OOP_DisposeObject(csd->native_modes[i].sync);
    FreeVec(csd->native_modes);
    csd->native_modes = NULL;
    csd->native_mode_count = 0;
}

VOID AmigaVideoDMEnum__Root__Get(OOP_Class *cl, OOP_Object *o, struct pRoot_Get *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);

    if (msg->attrID == aHidd_DMEnum_NumSyncs)
        *msg->storage = csd->native_mode_count;
    else
        OOP_DoSuperMethod(cl, o, &msg->mID);
}

HIDDT_ModeID *AmigaVideoDMEnum__Hidd_DMEnum__QueryModeIDs(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_QueryModeIDs *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct Library *UtilityBase = csd->cs_UtilityBase;
    ULONG minwidth = GetTagData(tHidd_GfxMode_MinWidth, 0, msg->queryTags);
    ULONG maxwidth = GetTagData(tHidd_GfxMode_MaxWidth, ~0UL, msg->queryTags);
    ULONG minheight = GetTagData(tHidd_GfxMode_MinHeight, 0, msg->queryTags);
    ULONG maxheight = GetTagData(tHidd_GfxMode_MaxHeight, ~0UL, msg->queryTags);
    HIDDT_ModeID *ids = AllocVec((csd->native_mode_count + 1) * sizeof(*ids), MEMF_PUBLIC);
    UWORD count = 0;

    if (!ids)
        return NULL;
    for (UWORD i = 0; i < csd->native_mode_count; ++i)
    {
        struct HIDD_FixedModeInfo info;
        ULONG id = csd->native_modes[i].modeid;

        ModeGeometry(csd, id, &info);
        if (info.width >= minwidth && info.width <= maxwidth &&
            info.height >= minheight && info.height <= maxheight)
            ids[count++] = id;
    }
    ids[count] = vHidd_ModeID_Invalid;
    return ids;
}

VOID AmigaVideoDMEnum__Hidd_DMEnum__ReleaseModeIDs(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_ReleaseModeIDs *msg)
{
    FreeVec(msg->modeIDs);
}

BOOL AmigaVideoDMEnum__Hidd_DMEnum__GetMode(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_GetMode *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct NativeChipsetMode *mode = FindMode(csd, msg->modeID);

    if (!mode)
        return FALSE;
    OOP_Object *sync = msg->syncPtr ? GetSync(csd, mode) : NULL;
    if (msg->syncPtr && !sync)
        return FALSE;
    if (msg->syncPtr)
        *msg->syncPtr = sync;
    if (msg->pixFmtPtr)
        *msg->pixFmtPtr = PixelFormat(csd, mode->modeid);
    return TRUE;
}

HIDDT_ModeID AmigaVideoDMEnum__Hidd_DMEnum__NextModeID(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_NextModeID *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct NativeChipsetMode *mode = csd->native_modes;

    if (msg->modeID != vHidd_ModeID_Invalid)
    {
        mode = FindMode(csd, msg->modeID);
        if (!mode)
            return vHidd_ModeID_Invalid;
        ++mode;
    }
    if (mode == csd->native_modes + csd->native_mode_count)
        return vHidd_ModeID_Invalid;

    if (msg->syncPtr)
    {
        *msg->syncPtr = GetSync(csd, mode);
        if (!*msg->syncPtr)
            return vHidd_ModeID_Invalid;
    }
    if (msg->pixFmtPtr)
        *msg->pixFmtPtr = PixelFormat(csd, mode->modeid);
    return mode->modeid;
}

static UBYTE SyncGroup(const struct amigavideo_staticdata *csd, ULONG mode)
{
    if (!csd->aga)
        return (mode & SPECIAL_MODE_MASK) ? 3 : Resolution(mode);
    return (mode & HAM_KEY) ? 2 : ((mode & EXTRAHALFBRITE_KEY) != 0);
}

OOP_Object *AmigaVideoDMEnum__Hidd_DMEnum__GetSync(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_GetSync *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    ULONG ordinal = msg->num;

    /* GetSync's historical order groups timing records by pixel format. */
    for (UBYTE group = 0; group < (csd->aga ? 3 : 4); ++group)
        for (UWORD i = 0; i < csd->native_mode_count; ++i)
            if (SyncGroup(csd, csd->native_modes[i].modeid) == group && ordinal-- == 0)
                return GetSync(csd, &csd->native_modes[i]);
    return NULL;
}

BOOL AmigaVideoDMEnum__Hidd_DMEnum__DescribeFixedMode(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_DescribeFixedMode *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    struct NativeChipsetMode *mode = FindMode(csd, msg->modeID);

    /* An exposed MonitorSpec can carry application-supplied aspect ratios. */
    if (!mode || mode->sync)
        return FALSE;
    ModeGeometry(csd, mode->modeid, msg->info);
    if (msg->withName)
        ModeName(mode->modeid, msg->info->name);
    return TRUE;
}

OOP_Object *AmigaVideoDMEnum__Hidd_DMEnum__FindSyncByName(OOP_Class *cl, OOP_Object *o,
    struct pHidd_DMEnum_FindSyncByName *msg)
{
    struct amigavideo_staticdata *csd = CSD(cl);
    char name[sizeof(((struct HIDD_FixedModeInfo *)0)->name)];

    for (UWORD i = 0; i < csd->native_mode_count; ++i)
    {
        struct NativeChipsetMode *mode = &csd->native_modes[i];
        ModeName(mode->modeid, name);
        if (!strcmp(msg->name, name))
            return GetSync(csd, mode);
    }
    return NULL;
}
