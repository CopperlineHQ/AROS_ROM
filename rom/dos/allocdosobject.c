/*
    Copyright (C) 1995-2026 The AROS Development Team. All rights reserved.

    Desc:
*/
#include <exec/memory.h>
#include <proto/exec.h>
#include <dos/exall.h>
#include <utility/tagitem.h>
#include <proto/utility.h>
#include <dos/rdargs.h>
#include <dos/dostags.h>
#include "dos_intern.h"

/* ADO lengths count characters. The BSTR also needs its terminator
 * and, on classic DOS, the length byte. Keep larger requested allocations
 * but limit the DOS setters to the 255 characters they support. */
static BSTR allocCliString(IPTR length, UBYTE *capacity)
{
    if ((SIPTR)length < 0)
        return BNULL;
    if (capacity)
        *capacity = length > 255 ? 255 : length;
    return MKBADDR(AllocVec(AROS_BSTR_MEMSIZE4LEN(length), MEMF_PUBLIC | MEMF_CLEAR));
}

/*****************************************************************************

    NAME */
#include <proto/dos.h>

        AROS_LH2(APTR, AllocDosObject,

/*  SYNOPSIS */
        AROS_LHA(ULONG                 , type, D1),
        AROS_LHA(const struct TagItem *, tags, D2),

/*  LOCATION */
        struct DosLibrary *, DOSBase, 38, Dos)

/*  FUNCTION
        Creates a new dos object of a given type. This memory has to be
        freed with FreeDosObject().

    INPUTS
        type - Object type.
        tags - Pointer to taglist array with additional information. See
               <dos/dostags.h> for a list of all supported tags.

    RESULT
        Pointer to new object or NULL, to indicate an error.

    NOTES

    EXAMPLE

    BUGS

    SEE ALSO

    INTERNALS

*****************************************************************************/
{
    AROS_LIBFUNC_INIT
    APTR mem;

    switch(type)
    {
    case DOS_FILEHANDLE:
        mem = AllocVec(sizeof(struct FileHandle), MEMF_CLEAR);

        if (mem != NULL)
        {
            struct FileHandle *fh = (struct FileHandle *)mem;

            fh->fh_Pos = -1;
            fh->fh_End = -1;

            fh->fh_Func2 = DOS_FH_MAGIC;
        }
        return mem;

    case DOS_FIB:
        return AllocVec(sizeof(struct FileInfoBlock), MEMF_CLEAR);

    case DOS_STDPKT:
        return allocdospacket();

    case DOS_EXALLCONTROL:
        return AllocVec(sizeof(struct InternalExAllControl), MEMF_CLEAR);

    case DOS_CLI:
        {
            struct InternalCLI *storage;
            struct CommandLineInterface *cli;
            struct TagItem defaults[] =
            {
                /* 0 */ { ADO_DirLen,       255 },
                /* 1 */ { ADO_CommNameLen,  255 },
                /* 2 */ { ADO_CommFileLen,  255 },
                /* 3 */ { ADO_PromptLen,    255 },
                        { TAG_END, 0 }
            };
            
            storage = AllocVec(sizeof(*storage), MEMF_CLEAR);
            if (!storage)
                goto enomem;
            cli = &storage->cli;
            cli->cli_FailLevel  = RETURN_ERROR;
            cli->cli_Background = DOSTRUE;
            ApplyTagChanges(defaults, (struct TagItem *)tags);

            cli->cli_SetName = allocCliString(defaults[0].ti_Data, &storage->dirLen);
            cli->cli_CommandName = allocCliString(defaults[1].ti_Data, &storage->commandLen);
            cli->cli_CommandFile = allocCliString(defaults[2].ti_Data, NULL);
            cli->cli_Prompt = allocCliString(defaults[3].ti_Data, &storage->promptLen);
            if (cli->cli_SetName && cli->cli_CommandName &&
                cli->cli_CommandFile && cli->cli_Prompt)
                return cli;

            FreeDosObject(DOS_CLI, cli);
enomem:
            SetIoErr(ERROR_NO_FREE_STORE);

            return NULL;
        }
        
    case DOS_RDARGS:
        return AllocVec(sizeof(struct RDArgs), MEMF_CLEAR);
    }

    SetIoErr(ERROR_BAD_NUMBER);

    return NULL;

    AROS_LIBFUNC_EXIT
} /* AllocDosObject */

/* Internal routines for packet allocation. Does not require DOSBase. */
struct DosPacket *allocdospacket(void)
{
    struct StandardPacket *sp;
    ULONG requirements = MEMF_CLEAR;

    sp = AllocVec(sizeof(struct StandardPacket), requirements);

    if (sp == NULL)
        return NULL;

    sp->sp_Pkt.dp_Link = &sp->sp_Msg;
    sp->sp_Msg.mn_Node.ln_Name = (char *)&sp->sp_Pkt;

    return &sp->sp_Pkt;
}
