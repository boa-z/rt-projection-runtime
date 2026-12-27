/* SPDX-License-Identifier: GPL-3.0-or-later */
/* RT-Thread receiver callbacks and display diagnostics. The adapter converts
 * AirPlay nanoseconds to the microseconds used by projection/video.h. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "projection_status.h"
#include "../include/projection/rtthread_video.h"

/* Starts the decoder and takes over the video layer.  Returns 0 on success,
 * a negative video error otherwise.  Safe to call again after stop(). */
int carplay_video_sink_start(uint16_t display_width, uint16_t display_height);

/* Optional host display policy. Register/unregister only while stopped, with
 * serialized start/stop ownership. true is delivered once per start, by the
 * decoder worker after the first successfully latched video frame. false is
 * delivered by stop after the worker is quiescent and video disabled, even if
 * no frame was displayed. No LVGL calls or lifecycle reentry from callbacks.
 * The context is borrowed until unregister returns; registration survives
 * restarts. With no observer, this sink never changes the host UI layer. */
typedef void (*carplay_video_display_cb_t)(bool active, void *context);
int carplay_video_sink_set_display_observer(carplay_video_display_cb_t, void *);

/* Ordinary-thread lifecycle calls serialize with a nonblocking gate. Contention
 * or worker self-join returns PROJECTION_ESTATE. Stop retires accepted queue/query
 * calls, then waits up to three seconds for the decoder. PROJECTION_ETIMEDOUT retains
 * all decoder/frame/display resources. PROJECTION_EIO retains those resources when
 * layer disable/vsync fails; retry stop before restart or releasing
 * the observer context. Success disables video and notifies host policy.
 * Lifecycle calls must not run from device/display callbacks. */
int carplay_video_sink_stop(void);

bool carplay_video_sink_is_running(void);
/* True only after a successful layer update and vsync in the current run.
 * Decoder frame statistics include failed presentations; they are not ready.
 * False while stopped/retiring. Host UI handoff is a separate policy result. */
bool carplay_video_sink_has_presented(void);

/* True after lost input or decoder failure until the stream recovers. */
bool carplay_video_sink_needs_keyframe(void);

/* NAL units waiting for the decoder.  Useful to pace a file feeder. */
size_t carplay_video_sink_pending(void);

/* Decoder counters since start; any output pointer may be NULL. Public queries
 * return false/zero while lifecycle retirement rejects new readers; frame
 * callbacks are ignored then. Counters are observational across fields. */
void carplay_video_sink_stats(unsigned *nals, unsigned *frames,
                              unsigned *dropped, unsigned *errors);

/* Drop-in carplay_app_screen_cb_t: queues the Annex-B data and returns. */
void carplay_video_sink_frame(bool configuration, const uint8_t *annex_b,
                              size_t annex_b_len, uint64_t sender_time_ns,
                              void *context);

/* Same queue admission, with the complete-message arrival time from the
 * RT-Thread receiver's monotonic clock. True means the queue accepted a copy.
 * Decoder output and display completion are reported separately. */
bool carplay_video_sink_frame_at(bool configuration, const uint8_t *annex_b,
                                 size_t annex_b_len, uint64_t sender_time_ns,
                                 uint64_t arrival_time_us);

typedef projection_video_perf_t carplay_video_perf_t;
typedef projection_video_window_t carplay_video_window_t;

/* Reads lifetime totals and closes the diagnostic window for its sole caller.
 * P95 is a histogram estimate. Maxima and samples are scoped to that window. */
void carplay_video_sink_perf(carplay_video_perf_t *stats);
