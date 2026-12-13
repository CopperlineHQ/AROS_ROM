/*
 * Copyright (C) 2012-2026, The AROS Development Team.  All rights reserved.
 * Author: Jason S. McMullan <jason.mcmullan@gmail.com>
 *
 * Licensed under the AROS PUBLIC LICENSE (APL) Version 1.1
 */

#ifndef AROS_GENMODULE_H
#define AROS_GENMODULE_H

/*
    Include the sub-include file for a particular CPU.
*/
#if defined __mc68000__
#   include <aros/m68k/genmodule.h>
#else
#   error unsupported CPU type
#endif

#endif /* AROS_GENMODULE_H */
