/*
 * Copyright (C) 2026, The AROS Development Team. All rights reserved.
 *
 * Final link of the ROM image (addresses come from --section-start). Each
 * bank gets its string and constant pools appended here, where the linker
 * merges them; see aros-rom.ld.
 */
SECTIONS
{
  .ext : { *(.ext) _extstr_start = .; *(.extstr) _extstr_end = .; *(.extsets) }
  .rom : { *(.rom) _romstr_start = .; *(.romstr) _romstr_end = .; *(.romsets) }
  .ss  : { *(.ss) }
}
