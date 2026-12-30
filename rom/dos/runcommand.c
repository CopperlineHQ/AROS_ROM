/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Execute a loaded command synchronously
*/

#include <aros/debug.h>

#include <proto/exec.h>
#include <proto/dos.h>

#include <exec/memory.h>
#include <utility/tagitem.h>
#include <dos/stdio.h>

#include "dos_intern.h"

/*****************************************************************************

    NAME */
#include <proto/dos.h>

        AROS_LH4(LONG, RunCommand,

/*  SYNOPSIS */
        AROS_LHA(BPTR,   segList,   D1),
        AROS_LHA(ULONG,  stacksize, D2),
        AROS_LHA(CONST_STRPTR, argptr,    D3),
        AROS_LHA(ULONG,  argsize,   D4),

/*  LOCATION */
        struct DosLibrary *, DOSBase, 84, Dos)

/*  FUNCTION
        RunCommand() will run the command loaded in the |segList| with the
        arguments specified with a new stack of |stacksize| bytes. Note
        that the stacksize may be extended if this is required.

        The return code of the command run will be returned.

        This call will not return until the command has completed.

    INPUTS
        segList         - segment of program to run.
        stacksize       - size of the stack to use.
        argptr          - pointer to NULL-terminated arguments.
        argsize         - size of the arguments string.

    RESULT
        The return code from the program, or -1 if the command could not be
        started (e.g. no memory for the stack). See also IoErr().

    NOTES
        Programs expect the argument string to end with a newline ('\n')
        character (ReadArgs() requires it to work properly).

    EXAMPLE

    BUGS

    SEE ALSO
        SystemTagList()

    INTERNALS

*****************************************************************************/
{
    AROS_LIBFUNC_INIT

    /* Get pointer to process structure */
    struct Process *me=(struct Process *)FindTask(NULL);
    volatile APTR oldReturnAddr;
    STRPTR oldargs;
    struct StackSwapStruct sss;
    struct StackSwapArgs args;
    UBYTE *stack;
    LONG ret;
    D(BOOL injected;)
    APTR seccookie = NULL;

    ASSERT_VALID_PROCESS(me);

    if(stacksize < PROC_STACKSIZE)
        stacksize = PROC_STACKSIZE;

    stack = DOS_ALLOC_COMMAND_STACK(segList, stacksize);
    if(stack==NULL)
        return -1;

    sss.stk_Lower=stack;
    sss.stk_Upper=stack+stacksize;
    sss.stk_Pointer = sss.stk_Upper;

    oldargs=me->pr_Arguments;
    me->pr_Arguments=(STRPTR)argptr;

    /*
     * Inject command arguments to the beginning of input handle. Guru Book mentions this.
     * This fixes for example AmigaOS' C:Execute
     */
    D(bug("RunCommand: segList @%p I=0x%p O=%p Args='%*s' Argsize=%u\n", BADDR(segList), Input(), Output(), argsize, argptr, argsize));
    D(injected = ) vbuf_inject(Input(), argptr, argsize);
    D(bug("RunCommand: Arguments %sinjected into FileHandle %p\n", injected ? "" : "not ", Input()));

    /* pr_ReturnAddr is set by CallEntry routine */
    oldReturnAddr = me->pr_ReturnAddr;

    args.Args[0] = (IPTR)argptr;
    args.Args[1] = argsize;
    args.Args[2] = (IPTR)AROS_SEG_DATA(segList);
    args.Args[3] = (IPTR)me;

    /* Multi-user: a setuid executable runs with the owner of its file */
    if (SECURITY_ACTIVE)
        seccookie = secSetUIDBegin(segList);

#ifdef DOS_REUSE_BOOT_PROCESS
    /* Exec stores the suspended shell's actual stack pointer in sss.
     * Only the outermost command owns this slot. A nested RunCommand
     * must never offer an application's stack to the boot console. */
    if (IDosBase(DOSBase)->bootShell == me && !IDosBase(DOSBase)->bootSwap)
        IDosBase(DOSBase)->bootSwap = &sss;
#endif
    ret = NewStackSwap(&sss, CallEntry, &args);
#ifdef DOS_REUSE_BOOT_PROCESS
    if (IDosBase(DOSBase)->bootSwap == &sss)
        IDosBase(DOSBase)->bootSwap = NULL;
#endif

    if (seccookie)
        secSetUIDEnd(seccookie);

    me->pr_ReturnAddr = oldReturnAddr;
    me->pr_Arguments  = oldargs;

    /* Flush the current CLI input stream
     * NOTE: AmigaOS 3.1's C:Execute closes Input(),
     *       so we need to catch that here.
     */
    if (Input())
    {
        struct FileHandle *in = (struct FileHandle *)BADDR(Input());
        if (in->fh_Func3 != -1)
        {
            /* IoErr() is the command's secondary result. The flush seeks
             * back over arguments the command did not read, and on a
             * stream that cannot seek it fails with an error of its own.
             */
            LONG result2 = IoErr();

            Flush(Input());
            SetIoErr(result2);
        }
    }

    DOS_FREE_COMMAND_STACK(stack, stacksize);
    
    return ret;
    
    AROS_LIBFUNC_EXIT
    
} /* RunCommand */
