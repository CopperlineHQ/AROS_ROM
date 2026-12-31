/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */

#ifndef KERNEL_ALERT_FRAME_H
#define KERNEL_ALERT_FRAME_H

#define ALERT_WIDTH 80
#define ALERT_HEADER_LINES 3

/* The renderer consumes one delimiter after each centered line, even
 * when the line ends at the frame edge rather than a newline. */
static inline unsigned int AlertLineLength(const char *text)
{
    unsigned int n = 0;
    while (n < ALERT_WIDTH - 2 && text[n] && text[n] != '\n' && text[n] != 0x0f)
        n++;
    return n;
}
#endif
