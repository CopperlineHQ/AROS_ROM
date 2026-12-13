/*
    Copyright (C) 2007-2026, The AROS Development Team. All rights reserved.

    C99 floating-point environment
*/

/* Use architecture-specific implementation if available */
#if defined __mc68000__
#   include <aros/m68k/fenv.h>

/* otherwise just use the stub implementation */
#elif !defined _STDC_FENV_H_
#define _STDC_FENV_H_

#include <aros/system.h>
#include <aros/types/fenv_t.h>

#define FE_ALL_EXCEPT   0

__BEGIN_DECLS

extern const fenv_t	__fe_dfl_env;
#define	FE_DFL_ENV	(&__fe_dfl_env)

/* Floating-point exceptions */
int feclearexcept(int excepts);
int fegetexceptflag(fexcept_t *flagp, int excepts);
int feraiseexcept(int excepts);
int fesetexceptflag(const fexcept_t *flagp, int excepts);
int fetestexcept(int excepts);

/* Rounding */
int fegetround(void);
int fesetround(int round);

/* Environment */
int fegetenv(fenv_t *envp);
int feholdexcept(fenv_t *envp);
int fesetenv(const fenv_t *envp);
int feupdateenv(const fenv_t *envp);

#if __BSD_VISIBLE
int feenableexcept(int mask);
int fedisableexcept(int mask);
int fegetexcept(void);
#endif

__END_DECLS

#endif
