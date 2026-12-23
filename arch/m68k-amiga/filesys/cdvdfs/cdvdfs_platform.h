/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#ifndef CDVDFS_PLATFORM_H
#define CDVDFS_PLATFORM_H

#include <string.h>

/* The native cd.device copies data out of its own Akiko DMA slots.
 * Other drivers may require a bounce buffer even for aligned memory. */
static inline int CDVDFS_DirectReads(const char *device)
{
    return strcmp(device, "cd.device") == 0;
}

#endif
