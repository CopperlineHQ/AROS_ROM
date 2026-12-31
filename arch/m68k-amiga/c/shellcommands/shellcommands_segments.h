/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef SHELLCOMMANDS_SEGMENTS_H
#define SHELLCOMMANDS_SEGMENTS_H

#include <dos/bptr.h>
#include <stddef.h>

/* DOS executes the payload immediately after the BPTR link. A zero
 * size marks a segment that UnLoadSeg must leave in place. */
struct shcommand
{
    struct AROSSegment sh_Segment;
    struct FullJumpVec sh_Code;
    CONST_STRPTR sh_Name __attribute__((aligned(4)));
};

_Static_assert(offsetof(struct shcommand, sh_Code) == AROS_SEG_HEADER,
               "embedded command entry must follow the segment link");
_Static_assert(__alignof__(struct shcommand) >= 4, "BPTR alignment");

#define __AROS_SH_DESCRIPTOR(name, numargs, templ) \
    { .sh_Code = { __AROS_ASMJMP, (APTR)name##_entry }, .sh_Name = stringify(name) }

#endif
