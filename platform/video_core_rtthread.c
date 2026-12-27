/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <rtthread.h>
#include <limits.h>
#include <stdatomic.h>
#include <string.h>
#include "projection/rtthread_video.h"
#include "video_internal.h"

#if defined(PROJECTION_EXTERNAL_VIDEO) && !defined(PROJECTION_VIDEO_BACKEND_OPS)
/* Compatibility with hosts implementing just projection/video.h. */
const projection_video_backend_t projection_video_backend = {
    .start = projection_video_start,
    .stop = projection_video_stop,
    .submit = projection_video_submit,
    .visible = projection_video_visible,
    .needs_keyframe = projection_video_needs_keyframe,
};
#endif

static projection_display_cb_t s_display_observer;
static void *s_display_context;

#define VIDEO_RETIRING (UINT_MAX ^ (UINT_MAX >> 1))
static atomic_uint s_video_access;
static atomic_flag s_video_lifecycle = ATOMIC_FLAG_INIT;

bool video_read_enter(void)
{
    unsigned access = atomic_load(&s_video_access);
    do
    {
        if ((access & VIDEO_RETIRING) || access == VIDEO_RETIRING - 1U)
            return false;
    } while (!atomic_compare_exchange_weak(&s_video_access, &access, access + 1U));
    return true;
}

void video_read_leave(void)
{
    atomic_fetch_sub(&s_video_access, 1U);
}

static void video_retire_readers(void)
{
    atomic_fetch_or(&s_video_access, VIDEO_RETIRING);
    while (atomic_load(&s_video_access) != VIDEO_RETIRING) rt_thread_mdelay(1);
}

static void video_lifecycle_leave(void)
{
    atomic_store(&s_video_access, 0U);
    atomic_flag_clear(&s_video_lifecycle);
}

static bool active, retiring;
/* C906 supplies native word-sized atomic exchange. */
static atomic_uint displayed;
static atomic_uint accepted, dropped, errors;

int projection_video_observe(projection_display_cb_t callback, void *context)
{
    if (atomic_flag_test_and_set(&s_video_lifecycle))
        return PROJECTION_ESTATE;
    if (!active)
    {
        s_display_observer = callback;
        s_display_context = context;
    }
    int result = active ? PROJECTION_ESTATE : PROJECTION_OK;
    atomic_flag_clear(&s_video_lifecycle);
    return result;
}

void projection_video_presented(void)
{
    if (!atomic_exchange(&displayed, true) && s_display_observer)
        s_display_observer(true, s_display_context);
}

int projection_rt_video_start(uint16_t width, uint16_t height, const char *device)
{
    if (!projection_video_backend.start || !projection_video_backend.stop ||
        !projection_video_backend.submit || !projection_video_backend.visible ||
        !projection_video_backend.needs_keyframe)
        return PROJECTION_EINVAL;
    if (atomic_flag_test_and_set(&s_video_lifecycle))
        return PROJECTION_ESTATE;
    video_retire_readers();
    int result = PROJECTION_ESTATE;
    if (!active)
    {
        atomic_store(&displayed, false);
        result = projection_video_backend.start(width, height, device);
        if (result == PROJECTION_OK)
        {
            atomic_store(&accepted, 0);
            atomic_store(&dropped, 0);
            atomic_store(&errors, 0);
            active = true;
        }
    }
    video_lifecycle_leave();
    return result;
}

int projection_rt_video_stop(void)
{
    if (atomic_flag_test_and_set(&s_video_lifecycle))
        return PROJECTION_ESTATE;
    if (active && projection_video_backend.on_worker && projection_video_backend.on_worker())
    {
        atomic_flag_clear(&s_video_lifecycle);
        return PROJECTION_ESTATE;
    }
    video_retire_readers();
    int result = PROJECTION_OK;
    if (active)
    {
        retiring = true;
        result = projection_video_backend.stop();
        if (result == PROJECTION_OK)
        {
            active = retiring = false;
            atomic_store(&displayed, false);
            if (s_display_observer)
                s_display_observer(false, s_display_context);
        }
    }
    video_lifecycle_leave();
    return result;
}

static bool running(void)
{
    return active && !retiring;
}

projection_video_result_t projection_rt_video_submit(bool configuration, const uint8_t *bytes,
                                                     size_t size, uint64_t pts_us, uint64_t arrival_us)
{
    if (!video_read_enter())
        return PROJECTION_VIDEO_FATAL;
    projection_video_result_t result = PROJECTION_VIDEO_FATAL;
    if (running())
    {
        result = projection_video_backend.submit(configuration, bytes, size, pts_us, arrival_us);
        if (!projection_video_backend.stats)
        {
            if (result == PROJECTION_VIDEO_QUEUED)
                atomic_fetch_add(&accepted, 1);
            else if (result == PROJECTION_VIDEO_FATAL)
                atomic_fetch_add(&errors, 1);
            else if (result != PROJECTION_VIDEO_DUPLICATE)
                atomic_fetch_add(&dropped, 1);
        }
        if (!atomic_load(&displayed) && projection_video_backend.visible())
            projection_video_presented();
    }
    video_read_leave();
    return result;
}

bool projection_rt_video_running(void)
{
    if (!video_read_enter())
        return false;
    bool result = running();
    video_read_leave();
    return result;
}

bool projection_rt_video_visible(void)
{
    if (!video_read_enter())
        return false;
    bool visible = running() && projection_video_backend.visible();
    if (visible)
        projection_video_presented();
    video_read_leave();
    return visible;
}

bool projection_rt_video_needs_keyframe(void)
{
    if (!video_read_enter())
        return false;
    bool needed = running() && projection_video_backend.needs_keyframe();
    video_read_leave();
    return needed;
}

size_t projection_rt_video_pending(void)
{
    if (!video_read_enter())
        return 0;
    size_t count = running() && projection_video_backend.pending ? projection_video_backend.pending() : 0;
    video_read_leave();
    return count;
}

void projection_rt_video_stats(unsigned *packets, unsigned *frames, unsigned *drops, unsigned *failures)
{
    unsigned p = 0, f = 0, d = 0, e = 0;
    if (video_read_enter())
    {
        if (projection_video_backend.stats)
            projection_video_backend.stats(&p, &f, &d, &e);
        else
        {
            p = atomic_load(&accepted);
            d = atomic_load(&dropped);
            e = atomic_load(&errors);
        }
        video_read_leave();
    }
    if (packets)
        *packets = p;
    if (frames)
        *frames = f;
    if (drops)
        *drops = d;
    if (failures)
        *failures = e;
}

void projection_rt_video_perf(projection_video_perf_t *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!projection_video_backend.perf)
    {
        projection_rt_video_stats(&out->packets, &out->frames, &out->drops, &out->errors);
        return;
    }
    if (video_read_enter())
    {
        projection_video_backend.perf(out);
        video_read_leave();
    }
}

#if !defined(PROJECTION_EXTERNAL_VIDEO) || defined(PROJECTION_VIDEO_BACKEND_OPS)
int projection_video_start(uint16_t width, uint16_t height, const char *device)
{
    return projection_rt_video_start(width, height, device);
}
int projection_video_stop(void)
{
    return projection_rt_video_stop();
}
projection_video_result_t projection_video_submit(bool configuration, const uint8_t *bytes,
                                                  size_t size, uint64_t pts_us, uint64_t arrival_us)
{
    return projection_rt_video_submit(configuration, bytes, size, pts_us, arrival_us);
}
bool projection_video_visible(void)
{
    return projection_rt_video_visible();
}
bool projection_video_needs_keyframe(void)
{
    return projection_rt_video_needs_keyframe();
}
#endif
