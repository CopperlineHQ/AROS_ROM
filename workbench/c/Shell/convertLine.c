/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.
 */

#include <aros/debug.h>

#include <proto/dos.h>
#include <proto/exec.h>

#include <string.h>
#include <strings.h>

#include "Shell.h"

static LONG convertLoop(LONG (*convertItem)(ShellState *, Buffer *, Buffer *, BOOL *),
                        LONG a, ShellState *ss, Buffer *in, Buffer *out)
{
    LONG c, p = 0, error, n = in->len;
    BOOL quoted = FALSE;

    bufferReset(out);

    for (; in->cur < n; p = c)
    {
        c = in->buf[in->cur];

        if (p == '*')
        {
            c = 0;
            if ((error = bufferCopy(in, out, 1, ss)))
                return error;
        }
        else if (c == '"')
        {
            quoted = !quoted;
            if ((error = bufferCopy(in, out, 1, ss)))
                return error;
        }
        else if (c == a)
        {
            if ((error = (*convertItem)(ss, in, out, &quoted)))
                return error;
        }
        else if (!quoted && c == ';' && c != ss->mchar0)
        {
             /* rest of line is comment, ignore it */
             break;
        }
        else if ((error = bufferCopy(in, out, 1, ss)))
            return error;
    }

    in->cur = n;
    return 0;
}

static LONG convertLoopRedir(ShellState *ss, Buffer *in, Buffer *out,
                             BOOL runCommand)
{
    LONG c, p = 0, error, n = in->len;
    BOOL quoted = FALSE;
    BOOL quietSwitch = FALSE;

    bufferReset(out);

    for (; in->cur < n; p = c)
    {
        BOOL errorRedir;

        DB2(bug("[convertLoopRedir] cur %u (%c)\n", in->cur, in->buf[in->cur]));
        c = in->buf[in->cur];

        errorRedir =
            !quoted &&
            p != '*' &&
            c == '*' &&
            ((in->cur + 1 < n && in->buf[in->cur + 1] == '>') ||
             (in->cur + 2 < n &&
              in->buf[in->cur + 1] == '<' &&
              in->buf[in->cur + 2] == '>'));

        /* Run's leading redirections apply to Run itself. From the child
         * command onward, retain the text for the background CLI to parse.
         * QUIET is Run's optional switch, not the child command's name. */
        if (runCommand && !quoted && c != ' ' && c != '\t' &&
            c != '\r' && c != '\n' && c != '<' && c != '>' && !errorRedir)
        {
            if (!quietSwitch && n - in->cur >= 5 &&
                strncasecmp(in->buf + in->cur, "QUIET", 5) == 0 &&
                (n - in->cur == 5 ||
                 strchr(" \t\r\n", in->buf[in->cur + 5]) != NULL))
            {
                if ((error = bufferCopy(in, out, 5, ss)))
                    return error;
                quietSwitch = TRUE;
                c = 0;
                continue;
            }
            return bufferCopy(in, out, n - in->cur, ss);
        }

        if (errorRedir)
        {
            c = 0;
            if ((error = convertRedir(ss, in, out)))
            {
                D(bug("[convertLoopRedir] convertRedir(%s) error %u\n",
                      in->buf, error));
                return error;
            }
        }
        else if (p == '*')
        {
            c = 0;
            if ((error = bufferCopy(in, out, 1, ss)))
                return error;
        }
        else if (c == '"')
        {
            quoted = !quoted;
            if ((error = bufferCopy(in, out, 1, ss)))
                return error;
        }
        else if (quoted)
        {
            if ((error = bufferCopy(in, out, 1, ss)))
                return error;
        }
        else if (c == '<' || c == '>')
        {
            if ((error = convertRedir(ss, in, out)))
            {
                D(bug("[convertLoopRedir] convertRedir(%s) error %u\n", in->buf, error));
                return error;
            }
        }
        else if ((error = bufferCopy(in, out, 1, ss)))
            return error;
    }

    in->cur = n;
    return 0;
}

/* Keep only the names used for cycle detection across expansions.
 * The line buffers belong to the caller and can be reused at each step. */
static LONG readCommand(ShellState *ss, Buffer *in, Buffer *out)
{
    STRPTR command = ss->command + 2;
    TEXT buf[FILE_MAX];
    Buffer seen = {0}, expanded = {0};
    LONG error = 0;

    for (;;)
    {
        LONG item, len;
        ULONG pos;
        Buffer alias;

        bufferReset(out);
        item = bufferReadItem(command, FILE_MAX, in, ss);
        if (item == ITEM_NOTHING)
            break;
        if (item == ITEM_QUOTED)
        {
            if (in->cur < in->len)
                ++in->cur; /* skip separator, no alias expansion */
            error = bufferCopy(in, out, in->len - in->cur, ss);
            break;
        }
        if (item != ITEM_UNQUOTED)
        {
            PutStr("Error in command name\n");
            error = ERROR_OBJECT_NOT_FOUND;
            break;
        }

        len = GetVar(command, buf, FILE_MAX, GVF_LOCAL_ONLY | LV_ALIAS);
        if (len <= 0)
        {
            error = bufferCopy(in, out, in->len - in->cur, ss);
            break;
        }

        /* As before, compare the first item before expanding variables.
         * The next iteration will read the actual command into ss again. */
        alias = (Buffer){ buf, len, 0, 0 };
        item = bufferReadItem(command, FILE_MAX, &alias, ss);
        if (item != ITEM_QUOTED && item != ITEM_UNQUOTED)
        {
            error = ERROR_LINE_TOO_LONG;
            break;
        }
        for (pos = 0; pos < seen.len; pos += strlen(seen.buf + pos) + 1)
        {
            if (!strcmp(command, seen.buf + pos))
            {
                error = ERROR_LINE_TOO_LONG;
                goto done;
            }
        }
        if ((error = bufferAppend(command, strlen(command) + 1, &seen, ss)))
            break;

        alias.cur = 0;
        if ((error = convertLoop(convertVar, '$', ss, &alias, &expanded)))
            break;

        /* An optional [] marks the insertion point for the arguments. */
        for (pos = 0; pos < expanded.len; ++pos)
            if (expanded.buf[pos] == '[' && expanded.buf[pos + 1] == ']')
                break;

        if ((error = bufferCopy(&expanded, out, pos, ss)))
            break;
        if (in->cur < in->len)
        {
            if (pos == expanded.len && buf[len - 1] != ' ' &&
                (error = bufferAppend(" ", 1, out, ss)))
                break;
            if ((error = bufferCopy(in, out, in->len - in->cur - 1, ss)))
                break;
        }
        if (pos < expanded.len)
        {
            expanded.cur += 2;
            if ((error = bufferCopy(&expanded, out, expanded.len - expanded.cur, ss)))
                break;
        }
        if ((error = bufferAppend("\n", 1, out, ss)))
            break;

        /* Don't swap the allocations: readLine relies on the original
         * command buffer retaining room for a full line. */
        bufferReset(in);
        if ((error = bufferCopy(out, in, out->len, ss)))
            break;
    }

done:
    bufferFree(&expanded, ss);
    bufferFree(&seen, ss);
    return error;
}

/* The shell has the following semantics when it comes to command lines:
   Redirection (<,>,>>) may be written anywhere (except before the command
   itself); the following item (as defined by ReadItem() is the redirection
   file. The first item of the command line is the command to be executed.
   This may be an alias, that is there is a Local LV_ALIAS variable that
   should be substituted for the command text. Aliasing only applies to
   commands and not to options, for instance. Run retains redirections after
   its child command for the background CLI. Variables (set by SetEnv or Set)
   may be referenced by prepending a '$' to the variable name. */
LONG convertLine(ShellState *ss, Buffer *in, Buffer *out, BOOL *haveCommand)
{
    LONG c = in->buf[in->cur], error;

    if (c == ';' && c != ss->mchar0) /* skip comment */
        return 0;

    if (c == ss->dot) /* .dot command at start of line */
        return convertLineDot(ss, in);

    /* Vars and BackTicks can't be properly handled by using FindItem() as
       it wouldn't find them when they aren't surrounded with blank spaces,
       so we handle them ourselves here. Environment variables are always
       referenced by prepending a '$' to their name, it's only scripts
       argument variables that can be referenced by prepending a modified
       (.dollar) sign. Environment variable names containing non-alpha-
       numerical characters must be surrounded with braces ( ${_} ).
       CLI number substitution <$$> handles .dollar and .bra and .ket
       signs subtitution.
       <$$> and Variables and BackTicks need to be handled only once per
       line, but in right order: Commodore's DPAT script builds an
       environment variable per script used, by including the current CLI's
       number in the variable name: $qw{$$} so we must first handle CLI
       number substitution, then extract variables, and then handle
       BackTicks nested commands.
     */

    /* PASS 1: `backticks` substitution */
    D(bug("[convertLine] Pass 1: on (%s)\n", in->buf));
    if ((error = convertLoop(convertBackTicks, '`', ss, in, out)))
    {
        D(bug("[convertLine] Pass 1: Error %lu parsing backticks\n", error));
        return error;
    }

    /* PASS 2: <args> substitution & CLI# <$$>*/
    D(bug("[convertLine] Pass 2: on (%s)\n", out->buf));
    if ((error = convertLoop(convertArg, ss->bra, ss, out, in)))
    {
        D(bug("[convertLine] Pass 2: Error %lu parsing <arguments> substitution and <$$> CLI#\n", error));
        return error;
    }

    /* PASS 3: ${vars} substitution */
    D(bug("[convertLine] Pass 3: on (%s)\n", in->buf));
    if ((error = convertLoop(convertVar, '$', ss, in, out)))
    {
        D(bug("[convertLine] Pass 3: Error %lu parsing variables\n", error));
        return error;
    }

    /* PASS 4: command & aliases */
    D(bug("[convertLine] Pass 4: on (%s)\n", out->buf));
    if ((error = readCommand(ss, out, in)))
    {
        D(bug("[convertLine] Pass 4: Error %lu parsing command/aliases\n",
            error));
        return error;
    }

    *haveCommand = TRUE;

    /* PASS 5: redirections */
    D(bug("[convertLine] Pass 5: cur %d len %d (%s)\n", in->cur, in->len, in->buf));
    error = convertLoopRedir(ss, in, out,
                            strcasecmp(FilePart(ss->command + 2), "Run") == 0);
    if (error)
    {
        D(bug("[convertLine] Pass 5: Error %lu parsing redirect\n", error));
        return error;
    }

    if (out->len == 0 || out->buf[out->len-1] != '\n')
    {
        /*
         * Make sure that the output buffer (command arguments) ends with a newline.
         * This is OS 3.1-compatible behavior. RunCommand() injects the supplied line
         * into command's Input(), but doesn't append a newline. And without a newline,
         * ReadArgs() will halt, waiting for it.
         */
        D(bug("[convertLine] Appending a newline\n"));
        error = bufferAppend("\n", 1, out, ss);
        if (error)
            return error;
    }

    error = Redirection_activateError(ss);
    if (error)
        return error;

    D(bug("[convertLine] Result: cur %d len %d (%s)\n", out->cur, out->len, out->buf));

    return 0;
}
