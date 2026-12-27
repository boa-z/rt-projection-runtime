/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_sink_rtthread.h"
#include "projection_rtthread.h"
#include "projection/video.h"

int carplay_video_sink_start(uint16_t width, uint16_t height)
{
    return projection_video_start(width, height, NULL);
}

int carplay_video_sink_stop(void)
{
    return projection_video_stop();
}

bool carplay_video_sink_has_presented(void)
{
    return projection_video_visible();
}

bool carplay_video_sink_needs_keyframe(void)
{
    return projection_video_needs_keyframe();
}

void carplay_video_sink_frame(bool configuration, const uint8_t *annex_b,
                              size_t length, uint64_t timestamp, void *context)
{
    (void)context;
    carplay_video_sink_frame_at(configuration, annex_b, length, timestamp, projection_now_us());
}

bool carplay_video_sink_frame_at(bool configuration, const uint8_t *bytes, size_t length,
                                 uint64_t sender_ns, uint64_t arrival_us)
{
    return projection_video_submit(configuration, bytes, length, sender_ns / 1000U, arrival_us) == PROJECTION_VIDEO_QUEUED;
}
