/*
    Copyright (C) 2010-2026, The AROS Development Team. All rights reserved.

    Desc: Alert context parsing routines
*/

#include <string.h>
#include <libraries/debug.h>
#include <proto/debug.h>

#define DEBUG_NOPRIVATEINLINE
#include "debug_intern.h"
#include "exec_intern.h"
#include "exec_util.h"
#include "etask.h"
#include "memory.h"

#define TRACE_DEPTH 10
#define DISS_DEPTH 5

static const char modstring[]  = "\n0x%P %s Segment %lu %s + 0x%P";
static const char funstring[]  = "\n0x%P %s Function %s + 0x%P";
static const char unknownstr[] = "\n0x%P Address not found";
static const char invalidstr[] = "\n0x%P Invalid stack frame address";
static const char illegalstr[] = "\n0x%P ******************************** <illegal address>";

/* Append register, memory and trace details to the current report. */
void FormatAlertExtra(struct AlertOutput *out, APTR stack, UBYTE type, APTR data, struct ExecBase *SysBase)
{
    struct Library *DebugBase = PrivExecBase(SysBase)->DebugBase;
    APTR dissCtx;

    switch (type)
    {
    case AT_CPU:
        AlertWrite(out, "\nCPU context:\n");
        FormatCPUContext(out, data, SysBase);
        break;

    case AT_MUNGWALL:
        AlertWrite(out, "\nMungwall data:\n");
        FormatMWContext(out, data, SysBase);
        break;

    case AT_MEMORY:
        AlertWrite(out, "\nMemory manager data:\n");
        FormatMMContext(out, data, SysBase);
        break;
    }

    if (type == AT_CPU && data && DebugBase && (((struct DebugBase *)DebugBase)->db_Flags & DBFF_DISASSEMBLE))
    {
        struct ExceptionContext *ctx = (struct ExceptionContext *)data;

        AlertWrite(out, "\n\nDisassembly:\n");

        if (TypeOfMem((APTR)ctx->PC))
        {
            struct TagItem instrTags[4];
            char insPad[(__WORDSIZE/2) + 1];
            APTR symaddr = NULL, symend = NULL;
            char *symname = NULL;
            ULONG x, inslen;

            /* GetCtxInstructionA() stores its results in the tags' data */
            instrTags[0].ti_Tag  = DCIT_Instruction_Offset;
            instrTags[0].ti_Data = 0;
            instrTags[1].ti_Tag  = DCIT_Instruction_HexStr;
            instrTags[1].ti_Data = 0;
            instrTags[2].ti_Tag  = DCIT_Instruction_Asm;
            instrTags[2].ti_Data = 0;
            instrTags[3].ti_Tag  = TAG_DONE;
            instrTags[3].ti_Data = 0;

            /* Always start disassembly at valid instruction:
                a) symbol start OR
                b) PC
               End disassembly at symbol end or after offset greater
               than being show. This guarantess correct disassemly of memory
            */
            if (DecodeLocation((APTR)ctx->PC,
                                DL_SymbolName, &symname,
                                DL_SymbolStart, &symaddr,
                                DL_SymbolEnd, &symend,
                                TAG_DONE))
            {
                if (symname)
                    AlertPrintf(out, "\n%p <%s>:\n", symaddr, symname);

                /* DecodeLocation returns TRUE when it finds the segment even if
                 * no symbol matches, in which case symaddr was forced to NULL.
                 * Never hand NULL to InitDisassembleCtx() below. */
                if (!symaddr)
                    symaddr = (APTR)ctx->PC;

                if (!symend || (symend > (APTR)(ctx->PC + ((sizeof(IPTR) * DISS_DEPTH)))))
                    symend = (APTR)(ctx->PC + (sizeof(IPTR) * DISS_DEPTH));
            }
            else
            {
                symaddr = (APTR)ctx->PC;
                symend = (APTR)(ctx->PC + (sizeof(IPTR) * DISS_DEPTH));
            }

            if ((dissCtx = InitDisassembleCtx(symaddr, symend, (APTR)ctx->PC)) != NULL)
            {
                APTR startaddr = NULL;

                while (DisassembleCtx(dissCtx) != 0) {
                    if (GetCtxInstructionA(dissCtx, instrTags) == 3)
                    {
                        const LONG offset = (LONG)instrTags[0].ti_Data;

                        if (offset < -(LONG)(sizeof(IPTR) * DISS_DEPTH / 2))
                            continue; /* Skip initial instructions */
                        else if (offset > (LONG)(sizeof(IPTR) * DISS_DEPTH / 2))
                            continue; /* Skip ending instructions */
                        else if (startaddr == NULL)
                        {
                            startaddr = (APTR)ctx->PC + offset;
                            if (offset != 0)
                                AlertPrintf(out, "<skipping %ld bytes>\n", startaddr - symaddr);

                            AlertPrintf(out, "\n%p:\n", startaddr);
                        }

                        /* output the offset */
                        AlertPrintf(out, "%4d%s: ", offset, (offset == 0) ? "*" : " ");

                        CONST_STRPTR hex = (CONST_STRPTR)instrTags[1].ti_Data;
                        inslen = hex ? strlen(hex) : 0;
                        for (x = 0; x + inslen + 1 < __WORDSIZE / 2; x++)
                            insPad[x] = ' ';
                        insPad[x] = 0;
                        AlertPrintf(out, "%s%s - %s\n", hex, insPad, instrTags[2].ti_Data);
                    }
                }
                FreeDisassembleCtx(dissCtx);
            }
        }
        else
        {
            AlertPrintf(out, illegalstr, (APTR)ctx->PC);
        }
    }

    /* If we have AlertStack, compose a backtrace */
    if (stack)
    {
        APTR fp = stack;
        ULONG i;

        AlertWrite(out, "\nStack trace:");

        for (i = 0; i < TRACE_DEPTH; i++)
        {
            /* Safety check: ensure that frame pointer address is valid */
            if (TypeOfMem(fp))
            {
                APTR caller = NULL;
                char *modname, *segname, *symname;
                void *segaddr, *symaddr;
                unsigned int segnum;

                fp = UnwindFrame(fp, &caller);

                if (type == AT_CPU && data && DebugBase && DecodeLocation(caller,
                                                DL_ModuleName , &modname, DL_SegmentNumber, &segnum ,
                                                DL_SegmentName, &segname, DL_SegmentStart , &segaddr,
                                                DL_SymbolName , &symname, DL_SymbolStart  , &symaddr,
                                                TAG_DONE))
                {
                    if (symaddr)
                    {
                        if (!symname)
                            symname = "- unknown -";

                        AlertPrintf(out, funstring, caller, modname, symname, caller - symaddr);
                    }
                    else
                    {
                        if (!segname)
                            segname = "- unknown -";

                        AlertPrintf(out, modstring, caller, modname, segnum, segname, caller - segaddr);
                    }
                }
                else
                    AlertPrintf(out, unknownstr, caller);
            }
            else
            {
                /* Invalid address stops unwinding */
                AlertPrintf(out, invalidstr, fp);
                break;
            }

            /* Stop if we have no more frames */
            if (!fp)
                break;
        }
    }
}
