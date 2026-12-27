/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "linux_demo.h"
#include "projection_clock.h"
#include <stdio.h>

int demo_video_open(const demo_options_t *options)
{
    return projection_video_start(options->width, options->height, options->framebuffer);
}

int demo_video_close(void)
{
    /* Let a transient display fence recover before the launcher exits. */
    int result = projection_video_stop();
    for (unsigned retry = 0; result != PROJECTION_OK && retry < 3; ++retry)
    {
        projection_sleep_ms(20);
        result = projection_video_stop();
    }
    if (result != PROJECTION_OK)
        fprintf(stderr, "projection: video shutdown failed rc=%d\n", result);
    return result;
}
