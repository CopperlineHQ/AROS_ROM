/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

/* Run on a fresh RAM: disk. Use packets to isolate the handler's cost
 * from the full path strings which StartNotify allocates in DOS. */
#include <aros/debug.h>
#include <dos/dosextens.h>
#include <dos/notify.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#define DIR "RAM:ramnotify-test"
#define FILE_NAME DIR "/watched"
#define MOVED DIR "/moved"
#define COUNT 64

static struct NotifyRequest watches[COUNT];
static ULONG failures;

static void check(BOOL ok, const char *what)
{
    if (!ok)
    {
        bug("RAM NOTIFY FAIL: %s\n", what);
        ++failures;
    }
}

static BOOL change(void)
{
    BPTR file = Open(FILE_NAME, MODE_NEWFILE);
    if (!file)
        return FALSE;
    LONG written = Write(file, "data", 4);
    return Close(file) && written == 4;
}

static BOOL packet(struct MsgPort *port, LONG action, struct NotifyRequest *nr)
{
    return DoPkt(port, action, (IPTR)nr, 0, 0, 0, 0) != DOSFALSE;
}

/* Leave several small ranges and enough total memory for all the watches.
 * Release the reservations before unregistering, even on a failed add. */
static void fragmented(struct MsgPort *port)
{
    struct { APTR start; ULONG size; } held[32];
    ULONG n = 0, count = 0, largest;

    while ((largest = AvailMem(MEMF_PUBLIC | MEMF_LARGEST)) > 768 && n < 32)
    {
        ULONG size = largest - 768;
        APTR start = AllocMem(size, MEMF_PUBLIC);
        if (!start)
            break;
        held[n].start = start;
        held[n++].size = size;
    }
    if (largest <= 768 && AvailMem(MEMF_PUBLIC) >= 1536)
        for (; count < COUNT; ++count)
            if (!packet(port, ACTION_ADD_NOTIFY, &watches[count]))
                break;
    while (n)
    {
        --n;
        FreeMem(held[n].start, held[n].size);
    }
    bug("RAM NOTIFY: %lu watches with largest block %lu\n", count, largest);
    check(count == COUNT, "register in fragmented memory");
    while (count)
        check(packet(port, ACTION_REMOVE_NOTIFY, &watches[--count]), "remove under test");
}

static void burst(struct MsgPort *port, BYTE bit)
{
    ULONG mask = 1UL << bit;
    ULONG i, count, before, during;

    for (i = 0; i < COUNT; ++i)
    {
        watches[i].nr_Name = watches[i].nr_FullName = FILE_NAME;
        watches[i].nr_Flags = NRF_SEND_SIGNAL;
        watches[i].nr_stuff.nr_Signal.nr_Task = FindTask(NULL);
        watches[i].nr_stuff.nr_Signal.nr_SignalNum = bit;
        watches[i].nr_UserData = i;
    }
    before = AvailMem(MEMF_PUBLIC);
    for (count = 0; count < COUNT; ++count)
        if (!packet(port, ACTION_ADD_NOTIFY, &watches[count]))
            break;
    during = AvailMem(MEMF_PUBLIC);
    bug("RAM NOTIFY: %lu watches cost %ld bytes\n", count, (LONG)(before - during));
    check(count == COUNT, "register missing names");
    /* Allow 1 KiB for 64 watches and 256 bytes for background variation. */
    check(during + 1280 >= before, "watch memory budget");

    SetSignal(0, mask);
    check(change() && (SetSignal(0, mask) & mask) != 0, "create watched file");
    for (i = 0; i < count; i += 2)
        check(packet(port, ACTION_REMOVE_NOTIFY, &watches[i]), "remove alternate watches");
    check(Rename(FILE_NAME, MOVED), "rename away");
    SetSignal(0, mask);
    check(Rename(MOVED, FILE_NAME) && (SetSignal(0, mask) & mask) != 0,
          "rematch remaining watches");
    check(DeleteFile(FILE_NAME), "delete watched file");
    for (i = 1; i < count; i += 2)
        check(packet(port, ACTION_REMOVE_NOTIFY, &watches[i]), "remove unmatched watches");
    for (i = 0; i < count; ++i)
        check(watches[i].nr_UserData == i, "preserve user data");
    SetSignal(0, mask);
    check(change() && !(SetSignal(0, mask) & mask), "no notification after removal");
    fragmented(port);
}

static void messages(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct NotifyRequest request = {0};
    struct NotifyMessage *msg;
    check(port != NULL, "create port");
    if (!port)
        return;
    request.nr_Name = FILE_NAME;
    request.nr_Flags = NRF_SEND_MESSAGE | NRF_WAIT_REPLY | NRF_NOTIFY_INITIAL;
    request.nr_stuff.nr_Msg.nr_Port = port;
    for (ULONG i = 0; i < 2; ++i)
    {
        if (!StartNotify(&request))
        {
            check(FALSE, "start or reuse message request");
            break;
        }
        msg = (struct NotifyMessage *)GetMsg(port);
        check(msg && msg->nm_NReq == &request && msg->nm_Class == NOTIFY_CLASS &&
              msg->nm_Code == NOTIFY_CODE, "initial message");
        check(change() && IsListEmpty(&port->mp_MsgList), "hold changes until reply");
        if (msg)
            ReplyMsg((struct Message *)msg);
        for (ULONG j = 0; j < 20 && IsListEmpty(&port->mp_MsgList); ++j)
            Delay(1);
        check(!IsListEmpty(&port->mp_MsgList), "deliver pending change");
        EndNotify(&request);
        check(IsListEmpty(&port->mp_MsgList), "drain queued notification");
    }
    check(change() && IsListEmpty(&port->mp_MsgList), "end message delivery");
    DeleteMsgPort(port);
}

int main(void)
{
    BPTR dir = CreateDir(DIR);
    if (!dir)
        return RETURN_FAIL;
    struct MsgPort *handler = ((struct FileLock *)BADDR(dir))->fl_Task;
    BYTE bit = AllocSignal(-1);
    check(bit >= 0, "reserve signal");
    if (bit >= 0)
    {
        burst(handler, bit);
        FreeSignal(bit);
        messages();
        check(DeleteFile(FILE_NAME), "remove test file");
    }
    UnLock(dir);
    check(DeleteFile(DIR), "remove test directory");
    bug("RAM NOTIFY TEST: %lu failures\n", failures);
    return failures ? RETURN_FAIL : RETURN_OK;
}
