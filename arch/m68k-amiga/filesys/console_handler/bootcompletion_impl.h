/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* The low-memory path follows a mounted directory using its regular DOS
 * packets. Input stays responsive during disk I/O. Modal selection is left
 * to the full handler, which can run it on a separate Process. */
struct NativeCompletion
{
    struct completioninfo edit;
    struct StandardPacket request;
    struct FileInfoBlock fib __attribute__((aligned(4)));
    ULONG path[AROS_BSTR_MEMSIZE4LEN(256) / sizeof(ULONG)];
    struct MsgPort *replies;
    struct MsgPort *filesystem;
    BPTR lock;
    UWORD matches;
};

static void SubmitCompletion(struct filehandle *fh, struct NativeCompletion *job, LONG action,
    IPTR first, IPTR second, IPTR third)
{
    struct DosPacket *dp = &job->request.sp_Pkt;
    dp->dp_Type = action;
    dp->dp_Arg1 = first;
    dp->dp_Arg2 = second;
    dp->dp_Arg3 = third;
    dp->dp_Res1 = DOSFALSE;
    dp->dp_Res2 = 0;
    SendPkt(dp, job->filesystem, job->replies);
}

static const ULONG completion_list_flags = LDF_DEVICES | LDF_VOLUMES | LDF_ASSIGNS | LDF_READ;

APTR BeginNativeCompletion(struct filehandle *fh, struct MsgPort *replies, BOOL include_info)
{
    struct NativeCompletion *job = AllocVec(sizeof(*job), MEMF_PUBLIC | MEMF_CLEAR | MEMF_NO_EXPUNGE);
    struct DosList *list = NULL;
    struct FileLock *origin = NULL;
    char *directory;
    char *colon;
    BPTR path;
    size_t size;

    if (!job)
        return NULL;
    job->edit.fh = fh;
    job->edit.withinfo = include_info;
    if (!PrepareCompletion(fh, &job->edit) || !*job->edit.filepart ||
        strpbrk(job->edit.filepart, "#?[]()~|%*") || strchr(job->edit.dirpart, '"'))
        goto fail;

    job->replies = replies;
    job->request.sp_Pkt.dp_Link = &job->request.sp_Msg;
    job->request.sp_Msg.mn_Length = sizeof(job->request);
    job->request.sp_Msg.mn_Node.ln_Name = (STRPTR)&job->request.sp_Pkt;
    job->request.sp_Msg.mn_Node.ln_Type = NT_MESSAGE;
    directory = job->edit.dirpart;
    colon = strchr(directory, ':');
    if (colon)
    {
        struct DosList *entry;

        list = AttemptLockDosList(completion_list_flags);
        if (!list)
            goto fail;
        *colon = '\0';
        entry = FindDosEntry(list, directory, completion_list_flags);
        *colon = ':';
        if (!entry || !entry->dol_Task)
            goto fail;
        if (entry->dol_Type == DLT_DIRECTORY && !entry->dol_misc.dol_assign.dol_List)
            origin = BADDR(entry->dol_Lock);
        else if (entry->dol_Type != DLT_VOLUME && entry->dol_Type != DLT_DEVICE)
            goto fail;
        job->filesystem = origin ? origin->fl_Task : entry->dol_Task;
        directory = colon + 1;
    }
    else
    {
        struct Message *pending = (struct Message *)GetHead((struct List *)&fh->pendingReads);
        struct DosPacket *read = pending ? (struct DosPacket *)pending->mn_Node.ln_Name : NULL;
        struct Task *task = read && (read->dp_Port->mp_Flags & PF_ACTION) == PA_SIGNAL
            ? read->dp_Port->mp_SigTask : NULL;
        if (!task || task->tc_Node.ln_Type != NT_PROCESS)
            goto fail;
        origin = BADDR(((struct Process *)task)->pr_CurrentDir);
        if (!origin)
            goto fail;
        job->filesystem = origin->fl_Task;
    }
    if (!job->filesystem)
        goto fail;

    size = strlen(directory);
    path = MKBADDR(job->path);
    CopyMem(directory, AROS_BSTR_ADDR(path), size + 1);
    AROS_BSTR_setstrlen(path, size);
    /* The worker holds Forbid. We post the lookup before the requester can
     * replace its directory and send an UnLock to the same handler. */
    SubmitCompletion(fh, job, ACTION_LOCATE_OBJECT, MKBADDR(origin), path, ACCESS_READ);
    if (list)
        UnLockDosList(completion_list_flags);
    return job;

fail:
    if (list)
        UnLockDosList(completion_list_flags);
    FreeVec(job);
    return NULL;
}

static void FoldNativeMatch(struct filehandle *fh, struct NativeCompletion *job)
{
    struct completioninfo *edit = &job->edit;
    BPTR bname = MKBADDR(job->fib.fib_FileName);
    CONST_STRPTR name = AROS_BSTR_ADDR(bname);
    size_t len = AROS_BSTR_strlen(bname);
    size_t prefix = strlen(edit->filepart);
    size_t dir = strlen(edit->dirpart);
    BOOL directory = job->fib.fib_DirEntryType > 0;

    if (!len || len >= sizeof(job->fib.fib_FileName) || len < prefix ||
        Strnicmp(name, edit->filepart, prefix) ||
        (!edit->withinfo && len >= 5 && !Strnicmp(name + len - 5, ".info", 5)) ||
        dir + len + sizeof("/") > sizeof(edit->match))
        return;

    if (job->matches++ != 0)
        return;
    CopyMem(edit->dirpart, edit->match, dir);
    CopyMem(name, edit->match + dir, len);
    if (directory)
        edit->match[dir + len++] = '/';
    edit->match[dir + len] = '\0';
}

static void ApplyNativeMatch(struct filehandle *fh, struct completioninfo *ci)
{
    size_t length;
    size_t backspaces = fh->inputpos - ci->wordstart;
    if ((ci->wordquoted || strchr(ci->match, ' ')) && !AddQuotes(ci, ci->match, sizeof(ci->match)))
        return;
    length = strlen(ci->match);
    if (backspaces + length >= sizeof(ci->match))
        return;
    memmove(ci->match + backspaces, ci->match, length + 1);
    SetMem(ci->match, 8, backspaces);
    InsertMatch(fh, ci);
}

/* Return TRUE when no further packet is outstanding. */
BOOL FinishNativeCompletion(struct filehandle *fh, APTR context)
{
    struct NativeCompletion *job = context;
    struct DosPacket *dp = &job->request.sp_Pkt;
    LONG next = ACTION_FREE_LOCK;

    switch (dp->dp_Type)
    {
    case ACTION_LOCATE_OBJECT:
        job->lock = (BPTR)dp->dp_Res1;
        if (!job->lock)
        {
            FreeVec(job);
            return TRUE;
        }
        next = ACTION_EXAMINE_OBJECT;
        break;
    case ACTION_EXAMINE_OBJECT:
        if (dp->dp_Res1 && job->fib.fib_DirEntryType > 0)
            next = ACTION_EXAMINE_NEXT;
        break;
    case ACTION_EXAMINE_NEXT:
        if (dp->dp_Res1)
        {
            FoldNativeMatch(fh, job);
            if (job->matches < 2)
                next = ACTION_EXAMINE_NEXT;
        }
        else if (dp->dp_Res2 != ERROR_NO_MORE_ENTRIES)
            job->matches = 0;
        break;
    case ACTION_FREE_LOCK:
        if (job->matches == 1)
            ApplyNativeMatch(fh, &job->edit);
        FreeVec(job);
        return TRUE;
    }
    SubmitCompletion(fh, job, next, job->lock, next == ACTION_FREE_LOCK ? 0 : MKBADDR(&job->fib), 0);
    return FALSE;
}
