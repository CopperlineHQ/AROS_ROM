#ifndef DOS_PLATFORM_H
#define DOS_PLATFORM_H

/* Architecture-specific DOS policy may be supplied by an earlier include
 * directory selected by the build system. */

#define DOS_PRIVATE_DISPLAY(ibase) FALSE
#define DOS_ALLOC_COMMAND_STACK(seg, size) AllocMem((size), MEMF_ANY)
#define DOS_FREE_COMMAND_STACK(stack, size) FreeMem((stack), (size))
#define DOS_ALLOW_READ(file, buffer, length) TRUE
#define DOS_DEFAULT_FREESEGLIST TRUE

#endif
