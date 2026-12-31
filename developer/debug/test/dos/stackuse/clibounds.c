/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run from a shell. Use synchronous children so they finish using the
 * shared code and data before the parent restores its prompt and exits. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <string.h>

static volatile ULONG failures, runs;
static char buf[258];

#define CHECK(expr) do { if (!(expr)) { \
    bug("CLI BOUNDS FAIL: %s\n", #expr); ++failures; \
} } while (0)

static LONG small(void)
{
    ++runs;
    CHECK(GetProgramName(buf, sizeof(buf)) && !strcmp(buf, "child"));
    CHECK(AROS_BSTR_strlen(Cli()->cli_Prompt) == 7 &&
          GetPrompt(buf, sizeof(buf)) && !strcmp(buf, "inherit"));

    CHECK(SetProgramName("ABCDE"));
    CHECK(!SetProgramName("abcdef"));
    CHECK(GetProgramName(buf, sizeof(buf)) && !strcmp(buf, "ABCDE"));

    CHECK(SetCurrentDirName("RAM:ab"));
    CHECK(!SetCurrentDirName("RAM:abc"));
    CHECK(GetCurrentDirName(buf, sizeof(buf)) && !strcmp(buf, "RAM:ab"));

    CHECK(SetPrompt("1234567"));
    CHECK(!SetPrompt("12345678"));
    CHECK(GetPrompt(buf, sizeof(buf)) && !strcmp(buf, "1234567"));
    CHECK(SetPrompt("") && GetPrompt(buf, sizeof(buf)) && !buf[0]);
    return RETURN_OK;
}

static LONG limits(void)
{
    static char name[257];
    ++runs;
    CHECK(SetCurrentDirName(""));
    CHECK(!SetCurrentDirName("x"));
    CHECK(GetCurrentDirName(buf, sizeof(buf)) && !buf[0]);

    memset(name, 'a', 255);
    CHECK(SetProgramName(name));
    name[255] = 'b';
    CHECK(!SetProgramName(name));
    name[255] = 0;
    CHECK(GetProgramName(buf, sizeof(buf)) && !strcmp(buf, name));
    return RETURN_OK;
}

int main(void)
{
    char saved[258];
    if (!GetPrompt(saved, sizeof(saved)) || !SetPrompt("inherited prompt"))
        return RETURN_FAIL;
    CHECK(CreateNewProcTags(NP_Entry, (IPTR)small, NP_Name, (IPTR)"child",
        NP_Cli, TRUE, NP_Synchronous, TRUE, ADO_CommNameLen, 5,
        ADO_DirLen, 6, ADO_PromptLen, 7, TAG_DONE));
    CHECK(GetPrompt(buf, sizeof(buf)) && !strcmp(buf, "inherited prompt"));
    CHECK(SetPrompt(saved));
    CHECK(runs == 1);
    if (!failures)
    {
        CHECK(CreateNewProcTags(NP_Entry, (IPTR)limits, NP_Cli, TRUE,
            NP_Synchronous, TRUE, ADO_DirLen, 0, TAG_DONE));
        CHECK(runs == 2);
    }
    bug("CLI BOUNDS TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
