/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One display owner per backend. Serialize start/stop and quiesce producers
 * before stop. A failed stop retains ownership until a successful retry.
 * Return zero for success or a negative error. A failed start rolls back
 * any partial acquisition. device is borrowed during start; NULL selects the board default. */
int projection_video_start(uint16_t width, uint16_t height, const char *device);
int projection_video_stop(void);

typedef enum
{
    PROJECTION_VIDEO_QUEUED,
    PROJECTION_VIDEO_DUPLICATE,
    PROJECTION_VIDEO_WAIT_IDR,
    PROJECTION_VIDEO_OVERFLOW,
    PROJECTION_VIDEO_FATAL
} projection_video_result_t;

/* One Annex-B access unit or an atomic SPS/PPS configuration. Input is
 * borrowed until return. QUEUED means copied, DUPLICATE already configured.
 * WAIT_IDR and OVERFLOW drop this unit; keep feeding recovery data. FATAL
 * rejects invalid input or a failed backend. Arrival uses the receiver's
 * monotonic clock, or zero if unavailable. PTS uses the sender clock. */
projection_video_result_t projection_video_submit(bool configuration, const uint8_t *bytes,
                                                  size_t size, uint64_t pts_us, uint64_t arrival_us);
/* A queued picture becomes visible only after display completion. */
bool projection_video_visible(void);
bool projection_video_needs_keyframe(void);
