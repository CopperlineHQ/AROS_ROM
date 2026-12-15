/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <aros/debug.h>
#include <dos/dos.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <string.h>

static BOOL Published(const char *name)
{
    BOOL found;

    ObtainSemaphoreShared(GfxBase->MonitorListSemaphore);
    found = FindName(&GfxBase->MonitorList, name) != NULL;
    ReleaseSemaphore(GfxBase->MonitorListSemaphore);
    return found;
}

static unsigned int PublishedModes(void)
{
    unsigned int count = 0;
    struct Node *node;

    ObtainSemaphoreShared(GfxBase->MonitorListSemaphore);
    ForeachNode(&GfxBase->MonitorList, node)
    {
        const char *name = node->ln_Name;

        if (name && (strncmp(name, "PAL:", 4) == 0 || strncmp(name, "NTSC:", 5) == 0))
            ++count;
    }
    ReleaseSemaphore(GfxBase->MonitorListSemaphore);
    return count;
}

static BOOL InspectMode(ULONG mode, struct NameInfo *name)
{
    struct DisplayInfo info;
    struct DimensionInfo dims;
    DisplayInfoHandle handle = FindDisplayInfo(mode);

    if (!handle ||
        GetDisplayInfoData(handle, (UBYTE *)&info, sizeof(info), DTAG_DISP, mode) != sizeof(info) ||
        GetDisplayInfoData(handle, (UBYTE *)&dims, sizeof(dims), DTAG_DIMS, mode) != sizeof(dims) ||
        GetDisplayInfoData(handle, (UBYTE *)name, sizeof(*name), DTAG_NAME, mode) != sizeof(*name))
        return FALSE;

    bug("CHIPSET MODE %08lx %s %ldx%ld d=%ld ras=%ld,%ld-%ld,%ld over=%ldx%ld "
        "flags=%08lx tick=%ld,%ld pixel=%ld rgb=%ld,%ld,%ld sprites=%ld comp=%08lx\n",
        mode, name->Name, (LONG)dims.Nominal.MaxX + 1, (LONG)dims.Nominal.MaxY + 1,
        (LONG)dims.MaxDepth, (LONG)dims.MinRasterWidth, (LONG)dims.MinRasterHeight,
        (LONG)dims.MaxRasterWidth, (LONG)dims.MaxRasterHeight,
        (LONG)dims.MaxOScan.MaxX + 1, (LONG)dims.MaxOScan.MaxY + 1,
        info.PropertyFlags, (LONG)info.Resolution.x, (LONG)info.Resolution.y,
        (LONG)info.PixelSpeed, (LONG)info.RedBits, (LONG)info.GreenBits, (LONG)info.BlueBits,
        (LONG)info.NumStdSprites, (ULONG)dims.reserved[0]);
    return TRUE;
}

static BOOL CheckMonitor(ULONG mode)
{
    struct MonitorInfo info;
    struct MonitorSpec *monitor = OpenMonitor(NULL, mode);
    BOOL correct = FALSE;

    if (monitor)
    {
        correct = GetDisplayInfoData(NULL, (UBYTE *)&info, sizeof(info), DTAG_MNTR, mode)
            == sizeof(info) && info.Mspc == monitor && info.PreferredModeID == mode;
        if (correct)
            bug("CHIPSET MONITOR %08lx %s rows=%ld clocks=%ld min=%ld tick=%ld,%ld\n",
                mode, monitor->ms_Node.xln_Name, (LONG)info.TotalRows,
                (LONG)info.TotalColorClocks, (LONG)info.MinRow,
                (LONG)info.ViewResolution.x, (LONG)info.ViewResolution.y);
        CloseMonitor(monitor);
    }

    return correct;
}

int main(void)
{
    ULONG modes[64];
    ULONG mode = INVALID_ID;
    unsigned int count = 0, cold = 0;
    BOOL catalog = TRUE, lazy = TRUE, lookups = TRUE, monitors = TRUE;
    char pending[DISPLAYNAMELEN] = {0};
    ULONG pending_id = INVALID_ID;
    unsigned int published = PublishedModes();

    while ((mode = NextDisplayInfo(mode)) != INVALID_ID)
    {
        struct NameInfo name;
        ULONG group = mode & MONITOR_ID_MASK;

        if (group != PAL_MONITOR_ID && group != NTSC_MONITOR_ID)
            continue;
        if (count == sizeof(modes) / sizeof(*modes) || !InspectMode(mode, &name))
        {
            catalog = FALSE;
            break;
        }
        modes[count++] = mode;
        if (!Published((const char *)name.Name))
        {
            ++cold;
            if (pending_id == INVALID_ID)
            {
                memcpy(pending, name.Name, sizeof(pending));
                pending_id = mode;
            }
        }
    }
    lazy = cold > 0 && PublishedModes() == published;
    if (pending_id != INVALID_ID)
    {
        struct MonitorSpec *by_name = OpenMonitor(pending, INVALID_ID);
        struct MonitorSpec *by_id = OpenMonitor(NULL, pending_id);

        lookups = by_name && by_name == by_id && Published(pending) &&
            PublishedModes() == published + 1;
        if (by_id)
            CloseMonitor(by_id);
        if (by_name)
            CloseMonitor(by_name);
    }
    for (unsigned int i = 0; i < count; ++i)
        monitors &= CheckMonitor(modes[i]);

    BOOL passed = count > 0 && catalog && lazy && lookups && monitors;
    bug("CHIPSET CATALOG TEST: %ld modes, %ld cold, catalog %ld, lookups %ld, monitors %ld, %s\n",
        (LONG)count, (LONG)cold, (LONG)catalog, (LONG)lookups, (LONG)monitors,
        passed ? "pass" : "fail");
    return passed ? RETURN_OK : RETURN_FAIL;
}
