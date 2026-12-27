/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_sink_rtthread.h"
#include "projection_rtthread.h"
#include "projection/video.h"

int carplay_video_sink_start(uint16_t width, uint16_t height)
{
    return projection_rt_video_start(width, height, NULL);
}

int carplay_video_sink_stop(void)
{
    return projection_rt_video_stop();
}

bool carplay_video_sink_has_presented(void)
{
    return projection_rt_video_visible();
}

bool carplay_video_sink_needs_keyframe(void)
{
    return projection_rt_video_needs_keyframe();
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
    return projection_rt_video_submit(configuration, bytes, length, sender_ns / 1000U, arrival_us) == PROJECTION_VIDEO_QUEUED;
}

int carplay_video_sink_set_display_observer(carplay_video_display_cb_t callback, void *context)
{
    return projection_video_observe(callback, context);
}
bool carplay_video_sink_is_running(void)
{
    return projection_rt_video_running();
}
size_t carplay_video_sink_pending(void)
{
    return projection_rt_video_pending();
}
void carplay_video_sink_stats(unsigned *packets, unsigned *frames, unsigned *drops, unsigned *errors)
{
    projection_rt_video_stats(packets, frames, drops, errors);
}
void carplay_video_sink_perf(carplay_video_perf_t *stats)
{
    projection_rt_video_perf(stats);
}
