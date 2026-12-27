/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "video.h"
#include "status.h"

/* Coherent diagnostic counters copied with interrupts briefly masked on this
 * single-core target. These are elapsed wall times, not isolated CPU costs. */
typedef struct
{
    unsigned peak, queue_p95_ms, queue_max_ms, decode_p95_us, decode_max_us;
    unsigned packet_waits, packet_wait_max_us, frame_starves;
    unsigned submit_max_us, fence_max_us, fence_fallbacks;
    unsigned alloc_max_us, copy_max_us, lock_wait_max_us, lock_hold_max_us;
    unsigned overflows, overflow_depth, overflow_oldest_ms;
    unsigned overflow_packet_waits, overflow_frame_starves;
    unsigned pressure_peak, deferred_outputs, discarded_outputs, recovery_filtered;
    unsigned rx_latch_samples, rx_latch_p95_ms, rx_latch_max_ms;
} projection_video_window_t;

typedef struct
{
    unsigned frames, latched, packets, drops, errors, pending, queue_peak;
    /* latched counts new decoded frames with a successful DE update/vsync,
     * including retained-frame retries, excluding static layout reapplication. */
    unsigned dequeued, decode_calls, present_calls;
    uint64_t queue_ms, decode_ms, present_ms;
    projection_video_window_t window;
} projection_video_perf_t;

typedef void (*projection_display_cb_t)(bool active, void *context);

/* One backend per physical display. Only the first five operations are required.
 * The worker can call projection_video_presented() on its first completed fence.
 * Otherwise the runtime samples visible() during delivery and status reads. */
typedef struct
{
    int (*start)(uint16_t width, uint16_t height, const char *device);
    int (*stop)(void);
    projection_video_result_t (*submit)(bool, const uint8_t *, size_t, uint64_t, uint64_t);
    bool (*visible)(void);
    bool (*needs_keyframe)(void);
    bool (*on_worker)(void);
    size_t (*pending)(void);
    void (*stats)(unsigned *, unsigned *, unsigned *, unsigned *);
    void (*perf)(projection_video_perf_t *);
} projection_video_backend_t;

extern const projection_video_backend_t projection_video_backend;
int projection_rt_video_start(uint16_t width, uint16_t height, const char *device);
int projection_rt_video_stop(void);
projection_video_result_t projection_rt_video_submit(bool configuration, const uint8_t *bytes,
                                                     size_t size, uint64_t pts_us, uint64_t arrival_us);
bool projection_rt_video_visible(void);
bool projection_rt_video_needs_keyframe(void);
bool projection_rt_video_running(void);
size_t projection_rt_video_pending(void);
void projection_rt_video_stats(unsigned *packets, unsigned *frames, unsigned *drops, unsigned *errors);
void projection_rt_video_perf(projection_video_perf_t *stats);
int projection_video_observe(projection_display_cb_t callback, void *context);
void projection_video_presented(void);
