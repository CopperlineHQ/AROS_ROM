#ifndef AMIGAVIDEO_HIDD_H
#define AMIGAVIDEO_HIDD_H

/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#include <exec/libraries.h>
#include <oop/oop.h>
#include <exec/semaphores.h>
#include <exec/interrupts.h>
#include <graphics/gfxbase.h>
#include <graphics/copper.h>
#include <interface/Hidd_AmigaGfx.h>

#include "amigavideo_intern.h"

/* Private instance data for Gfx hidd class */
struct amigagfx_data
{
    struct MinList              bitmaps;		/* Currently shown bitmap objects       */
};

#endif /* AMIGAVIDEO_HIDD_H */
