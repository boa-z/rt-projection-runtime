/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "video.h"

/* The Linux display owner outlives individual IPC streams. End a session
 * before replacing its source. Discard queued pictures on discontinuity,
 * retain configuration on resync, clear it on session end. */
void projection_video_source(uint64_t session, uint32_t stream);
void projection_video_session(bool live);
void projection_video_resync(int error);
unsigned projection_video_generation(void);
void projection_video_focus(bool focused);
#ifdef PROJECTION_VIDEO_BACKPRESSURE
/* Leave the next IPC packet in the socket until the backend has a free slot. */
bool projection_video_full(void);
#endif
