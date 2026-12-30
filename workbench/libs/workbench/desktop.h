/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef WORKBENCH_DESKTOP_H
#define WORKBENCH_DESKTOP_H

/* Private WorkbenchControlA protocol between the ROM desktop and library.
 * Older libraries leave the signal mask at zero, using RegisterWorkbench's
 * separate handler as usual. */
#define WBCTRLA_AttachHandler   (TAG_USER + 0x57420001) /* ULONG *signalMask */
#define WBCTRLA_DispatchHandler (TAG_USER + 0x57420002) /* ULONG signals */

#endif
