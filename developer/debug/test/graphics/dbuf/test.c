/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
int main(void)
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
                fprintf(stderr, "freeing buffer %u gave buffer %u incorrect replies\n",
                        victim, i);
                failures++;
            }
        }
    }
    printf("DBufInfo: %u failures\n", failures);
    return failures ? 20 : 0;
}
