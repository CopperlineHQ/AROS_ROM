/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
static unsigned check_replies(int repeat)
{
    unsigned failures = 0;

    /* Simulate stopping playback between a bitmap swap and VBlank.
     * Remove the head, middle, tail or an unrelated buffer. */
    for (unsigned victim = 0; victim < 4; victim++)
    {
        struct GfxBase gfx = { 0 };
        struct DBufInfo buffers[4] = { 0 };

        for (unsigned i = 0; i < 3; i++)
            internal_QueueDBufInfo(&buffers[i], &gfx);
        /* Repeat the head, middle or tail before the same VBlank. */
        if (repeat >= 0)
            internal_QueueDBufInfo(&buffers[repeat], &gfx);
        release(NULL, &gfx);
        release(&buffers[victim], &gfx);
        if (disabled || !buffers[victim].freed)
            abort();
        TOF_VBlank(&gfx);
        TOF_VBlank(&gfx);
        for (unsigned i = 0; i < 4; i++)
        {
            unsigned expected = i < 3 && i != victim;
            if (buffers[i].dbi_SafeMessage != expected ||
                buffers[i].dbi_DispMessage != expected)
            {
                fprintf(stderr, "repeat %d, freeing buffer %u gave buffer %u incorrect replies\n",
                        repeat, victim, i);
                failures++;
            }
        }
    }
    return failures;
}

int main(void)
{
    unsigned failures = check_replies(-1);

    for (int repeat = 0; repeat < 3; repeat++)
        failures += check_replies(repeat);
    printf("DBufInfo: %u failures\n", failures);
    return failures ? 20 : 0;
}
