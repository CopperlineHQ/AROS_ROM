#ifndef _STDC_STDDEF_H_
#define _STDC_STDDEF_H_

/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
    $Id$

    Desc: C99 header file stddef.h
*/

#include <aros/types/ptrdiff_t.h>
#include <aros/types/size_t.h>
#include <aros/types/wchar_t.h>
/* The compiler may already have supplied max_align_t via <stddef.h>. */
#if !defined(_GCC_MAX_ALIGN_T) && !defined(__CLANG_MAX_ALIGN_T_DEFINED)
#include <aros/types/max_align_t.h>
#endif
#include <aros/types/null.h>

#ifdef __GNUC__
#define offsetof(type, member)      __builtin_offsetof(type, member)
#else
#define offsetof(type, member)	    ((size_t)(&((type *)0)->member))
#endif

#endif /* _STDC_STDDEF_H_ */
