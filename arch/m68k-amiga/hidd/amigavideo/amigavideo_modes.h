/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef AMIGAVIDEO_MODES_H
#define AMIGAVIDEO_MODES_H

#define SPECIAL_MODE_MASK (EXTRAHALFBRITE_KEY | HAM_KEY)

struct amigavideo_staticdata;

BOOL AmigaVideo_InitModes(struct amigavideo_staticdata *csd);
void AmigaVideo_FreeModes(struct amigavideo_staticdata *csd);

#endif
