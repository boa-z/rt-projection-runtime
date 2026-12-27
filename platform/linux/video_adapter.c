/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "linux_demo.h"
#include "rtcp_linux.h"
#include <stdio.h>

static int packet_in(rtcp_video_message_type_t type, uint8_t *bytes, size_t size,
                     size_t prefix, uint64_t timestamp, uint64_t arrival, void *context)
{
    (void)prefix;
    (void)context;
    return projection_video_submit(type == RTCP_VIDEO_CONFIG_H264, bytes, size, timestamp / 1000, arrival) == PROJECTION_VIDEO_FATAL
               ? RTCP_EINVAL
               : RTCP_OK;
}

int demo_video_open(const demo_options_t *options, rtcp_media_backend_t *media)
{
    int result = projection_video_start(options->width, options->height, options->framebuffer);
    if (result == RTCP_OK)
        media->on_video = packet_in;
    return result;
}

int demo_video_close(void)
{
    /* Let a transient display fence recover before the launcher exits. */
    int result = projection_video_stop();
    for (unsigned retry = 0; result != RTCP_OK && retry < 3; ++retry)
    {
        rtcp_os_linux.sleep_ms(20);
        result = projection_video_stop();
    }
    if (result != RTCP_OK)
        fprintf(stderr, "projection: video shutdown failed rc=%d\n", result);
    return result;
}
