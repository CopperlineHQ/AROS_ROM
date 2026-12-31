/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

static void compare(const char *text)
{
    struct KernelBase expected = {0};
    struct ExecBase sys;
    struct AlertStream stream = {
        AlertBufferOutput(sys.AlertBuffer, sizeof(sys.AlertBuffer)), &sys, 0
    };
    stream.out.overflow = StreamAlert;
    console.used = 0;
    krnDisplayAlert(text, &expected);

    /* Each separate RawDoFmt field includes a terminator. */
    for (const char *p = text; *p; ++p)
    {
        AlertPutCh(&stream.out, *p);
        AlertPutCh(&stream.out, 0);
    }
    FinishAlertStream(&stream);

    assert(console.used == expected.used);
    assert(memcmp(console.text, expected.text, console.used) == 0);
}

int main(void)
{
    struct ExceptionContext regs = {0};
    struct ExecBase sys;
    char field[3];
    struct AlertOutput reg = AlertBufferOutput(field, sizeof(field));
    FormatCPUContext(NULL, &regs, &sys);
    assert(serial == 1);
    FormatCPUContext(&reg, &regs, &sys);
    assert(strcmp(field, "D0") == 0 && serial == 1);

    char message[4097];
    char small[9] = "--------";
    struct AlertOutput requester = AlertBufferOutput(small, 8);
    AlertWrite(&requester, "1234");
    AlertWrite(&requester, "56789");
    assert(strcmp(small, "1234567") == 0 && small[8] == 0);

    for (unsigned n = 0; n < sizeof(message); ++n)
    {
        message[n] = 0;
        compare(message);
        message[n] = 'a' + n % 26;
    }
    for (unsigned n = 0; n < 300; ++n)
    {
        snprintf(message, sizeof(message),
                 "Software Failure!\nTask : 0x1234 - %*s\nError: 0x80000004\n"
                 "CPU context:\nD0: %0400d\nPC: 01234567\n", n, "T", 1);
        compare(message);
        message[17] = 0x0f;
        compare(message);
    }
    puts("Alert output matched 4697 complete kernel reports");
    return 0;
}
