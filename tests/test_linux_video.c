#define ioctl             video_ioctl
#define projection_now_ms video_now_ms
#include "../platform/artinchip/luban/video.c"
#undef projection_now_ms
#undef ioctl
#include <assert.h>
#include <stdarg.h>

struct mpp_decoder
{
    int first_fd;
    bool destroyed;
};

static uint64_t clock_ms;
static unsigned failed_fences;
static bool fail_disable;
static char events[256];
static size_t used;

uint64_t video_now_ms(void)
{
    return clock_ms;
}

static void record(const char *event, int value)
{
    int length = snprintf(events + used, sizeof(events) - used, "%s%s%d", used ? " " : "", event, value);
    assert(length > 0 && (size_t)length < sizeof(events) - used);
    used += (size_t)length;
}

static void expect(const char *sequence)
{
    if (strcmp(events, sequence))
        fprintf(stderr, "expected: %s\nobserved: %s\n", sequence, events);
    assert(!strcmp(events, sequence));
    events[0] = 0;
    used = 0;
}

int video_ioctl(int fd, unsigned long request, ...)
{
    assert(fd == video.fd);
    if (request == AICFB_WAIT_FOR_VSYNC)
    {
        record("vsync", failed_fences ? -1 : 0);
        if (!failed_fences)
            return 0;
        --failed_fences;
        return -1;
    }
    va_list args;
    va_start(args, request);
    int result = 0;
    if (request == AICFB_UPDATE_LAYER_CONFIG)
    {
        struct aicfb_layer_data *data = va_arg(args, struct aicfb_layer_data *);
        assert(data->layer_id == AICFB_LAYER_TYPE_VIDEO);
        record("layer", data->enable ? data->buf.fd[0] : 0);
        if (!data->enable && fail_disable)
            result = -1;
    }
    else
    {
        assert(request == AICFB_ADD_DMABUF || request == AICFB_RM_DMABUF);
        struct dma_buf_info *buffer = va_arg(args, struct dma_buf_info *);
        record(request == AICFB_ADD_DMABUF ? "add" : "rm", buffer->fd);
    }
    va_end(args);
    return result;
}

int mpp_decoder_put_frame(struct mpp_decoder *decoder, struct mpp_frame *frame)
{
    assert(!decoder->destroyed && decoder->first_fd == frame->buf.fd[0]);
    record("put", frame->buf.fd[0]);
    return DEC_OK;
}

void mpp_decoder_destory(struct mpp_decoder *decoder)
{
    assert(!decoder->destroyed);
    record("destroy", decoder->first_fd);
    decoder->destroyed = true;
}

static int present(struct mpp_decoder *decoder, scanout_t *held, scanout_t *pending)
{
    int base = decoder->first_fd;
    struct mpp_frame frame = { .buf = { .format = MPP_FMT_YUV420P, .size = { 800, 480 }, .fd = { base, base + 1, base + 2 } } };
    int result = show_frame(&frame, held, pending, decoder, projection_video_generation());
    return result == DEC_OK ? finish_frame(held, pending, decoder) : result;
}

static carplay_fusion_snapshot_t snapshot(void)
{
    carplay_fusion_snapshot_t state;
    carplay_fusion_snapshot((uint32_t)clock_ms, &state);
    return state;
}

static const uint8_t config[] = { 0, 0, 0, 1, 0x67, 0x42, 0, 0, 0, 1, 0x68, 0xce };
static const uint8_t idr[] = { 0, 0, 1, 0x65, 0x80 };
static const uint8_t predicted[] = { 0, 0, 1, 0x41, 0x80 };

static void test_duplicate(void)
{
    assert(projection_video_submit(false, idr, sizeof(idr), 0, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(projection_video_submit(true, config, sizeof(config), 0, 0) == PROJECTION_VIDEO_QUEUED);
    assert(projection_video_submit(false, predicted, sizeof(predicted), 1, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(projection_video_submit(false, idr, sizeof(idr), 2, 0) == PROJECTION_VIDEO_QUEUED);
    assert(projection_video_visible());
    unsigned generation = projection_video_generation();
    uint8_t copy[sizeof(config)];
    memcpy(copy, config, sizeof(copy));
    assert(projection_video_submit(true, copy, sizeof(copy), 3, 0) == PROJECTION_VIDEO_DUPLICATE);
    assert(video.count == 1 && projection_video_generation() == generation && !video.waiting_idr);
    assert(video.frames[video.first].timestamp == 2 && projection_video_visible());
    assert(!projection_video_needs_keyframe());
    assert(projection_video_submit(false, predicted, sizeof(predicted), 4, 0) == PROJECTION_VIDEO_QUEUED);
}

static void check_recovery(unsigned generation)
{
    const uint8_t continuation[] = { 0, 0, 1, 0x65, 0x40 };
    assert(!video.count && video.waiting_idr && projection_video_visible());
    assert(projection_video_generation() == generation);
    assert(video.config_size == sizeof(config) && !memcmp(video.config, config, sizeof(config)));
    video.retry_at = 0;
    assert(projection_video_needs_keyframe());
    clock_ms += 499;
    assert(!projection_video_needs_keyframe());
    ++clock_ms;
    assert(projection_video_needs_keyframe());
    assert(projection_video_submit(true, config, sizeof(config), 7, 0) == PROJECTION_VIDEO_DUPLICATE);
    assert(projection_video_submit(false, predicted, sizeof(predicted), 8, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(projection_video_submit(false, continuation, sizeof(continuation), 9, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(projection_video_submit(false, idr, sizeof(idr) - 1, 10, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(!video.count && projection_video_visible());
    assert(projection_video_submit(false, idr, sizeof(idr), 11, 0) == PROJECTION_VIDEO_QUEUED);
    assert(video.count == 1 && !video.waiting_idr && projection_video_visible());
    const encoded_frame_t *frame = &video.frames[video.first];
    assert(frame->idr && frame->timestamp == 11 && frame->size == sizeof(idr));
    assert(!memcmp(frame->bytes, idr, sizeof(idr)));
    assert(projection_video_submit(false, predicted, sizeof(predicted), 12, 0) == PROJECTION_VIDEO_QUEUED);
}

static void test_recovery(void)
{
    unsigned generation = projection_video_generation();
    for (unsigned index = video.count; index < FRAME_COUNT; ++index)
        assert(projection_video_submit(false, predicted, sizeof(predicted), 5, 0) == PROJECTION_VIDEO_QUEUED);
    assert(projection_video_full());
    assert(projection_video_submit(false, predicted, sizeof(predicted), 6, 0) == PROJECTION_VIDEO_OVERFLOW);
    assert(!projection_video_full());
    check_recovery(generation);
    projection_video_resync(-1);
    assert(projection_video_visible() && !projection_video_needs_keyframe());
    clock_ms += 499;
    projection_video_resync(-1);
    assert(projection_video_visible() && !projection_video_needs_keyframe());
    ++clock_ms;
    assert(projection_video_needs_keyframe());
    check_recovery(generation);
    static const uint8_t oversized[FRAME_CAP + 1];
    assert(projection_video_submit(false, oversized, sizeof(oversized), 13, 0) == PROJECTION_VIDEO_OVERFLOW);
    check_recovery(generation);
    for (unsigned index = video.count; index < FRAME_COUNT; ++index)
        assert(projection_video_submit(false, predicted, sizeof(predicted), 14, 0) == PROJECTION_VIDEO_QUEUED);
    assert(projection_video_submit(false, idr, sizeof(idr), 15, 0) == PROJECTION_VIDEO_QUEUED);
    assert(video.count == 1 && video.frames[video.first].timestamp == 15);
    assert(projection_video_visible() && !projection_video_needs_keyframe());
}

static void test_session_end(void)
{
    projection_video_session(false);
    assert(!projection_video_visible() && !video.count && !video.config_size);
    assert(!projection_video_needs_keyframe() && !snapshot().video_active);
    assert(!carplay_fusion_resume_latched_projection());
    projection_video_session(true);
    assert(projection_video_submit(false, idr, sizeof(idr), 0, 0) == PROJECTION_VIDEO_WAIT_IDR);
    assert(projection_video_submit(true, config, sizeof(config), 0, 0) == PROJECTION_VIDEO_QUEUED);
    unsigned generation = projection_video_generation();
    uint8_t changed[sizeof(config)];
    memcpy(changed, config, sizeof(config));
    changed[sizeof(changed) - 1] ^= 1;
    assert(projection_video_submit(true, changed, sizeof(changed), 0, 0) == PROJECTION_VIDEO_QUEUED);
    assert(projection_video_generation() != generation && video.waiting_idr);
    projection_video_session(false);
}

static void test_fences(void)
{
    struct mpp_decoder first = { .first_fd = 10 }, second = { .first_fd = 20 };
    scanout_t held = { 0 }, pending = { 0 };
    assert(present(&first, &held, &pending) == DEC_OK);
    expect("add10 add11 add12 layer10 vsync0");
    assert(held.owner == &first && !pending.owner && projection_video_visible());
    failed_fences = 3;
    assert(present(&second, &held, &pending) == PROJECTION_EIO);
    expect("add20 add21 add22 layer20 vsync-1 vsync-1 vsync-1");
    assert(held.owner == &first && pending.owner == &second && projection_video_visible());
    fail_disable = true;
    assert(!release_output(&second, &held, &pending));
    expect("layer0");
    fail_disable = false;
    failed_fences = 3;
    assert(!release_output(&second, &held, &pending));
    expect("layer0 vsync-1 vsync-1 vsync-1");
    assert(held.owner == &first && pending.owner == &second);
    failed_fences = 1;
    assert(release_output(&second, &held, &pending));
    expect("layer0 vsync-1 vsync0 rm12 rm11 rm10 put10 destroy10 rm22 rm21 rm20 put20");
    assert(!held.owner && !pending.owner && first.destroyed && !second.destroyed);
    assert(release_output(&second, &held, &pending));
    expect("");
    projection_video_session(false);
}

static void test_fusion(void)
{
    struct mpp_decoder first = { .first_fd = 30 }, second = { .first_fd = 40 };
    scanout_t held = { 0 }, pending = { 0 };
    projection_video_session(true);
    assert(carplay_fusion_set_mode(CARPLAY_FULLSCREEN) == PROJECTION_OK);
    assert(present(&first, &held, &pending) == DEC_OK);
    expect("add30 add31 add32 layer30 vsync0");
    assert(snapshot().effective == CARPLAY_FULLSCREEN);
    test_duplicate();
    test_recovery();
    carplay_fusion_set_projection_hidden(true);
    assert(snapshot().effective == CARPLAY_LOCAL && snapshot().video_active && projection_video_visible());
    assert(!carplay_fusion_resume_latched_projection());
    carplay_fusion_resume_projection_on_frame();
    assert(carplay_fusion_resume_latched_projection());
    assert(snapshot().effective == CARPLAY_FULLSCREEN && !carplay_fusion_resume_latched_projection());
    carplay_fusion_set_projection_hidden(true);
    carplay_fusion_resume_projection_on_frame();
    assert(carplay_fusion_set_mode(CARPLAY_FUSION) == PROJECTION_OK);
    assert(!carplay_fusion_resume_latched_projection());
    assert(snapshot().effective == CARPLAY_LOCAL);
    assert(present(&second, &held, &pending) == DEC_OK);
    expect("add40 add41 add42 layer40 vsync0 rm32 rm31 rm30 put30 destroy30");
    carplay_fusion_snapshot_t state = snapshot();
    assert(state.effective == CARPLAY_FUSION && state.video_generation == state.generation);
    assert(state.logical_width == video.width - state.local_width);
    carplay_fusion_set_projection_hidden(true);
    carplay_fusion_resume_projection_on_frame();
    test_session_end();
    assert(release_output(&second, &held, &pending));
    expect("layer0 vsync0 rm42 rm41 rm40 put40");
}

int main(void)
{
    assert(projection_video_submit(true, config, sizeof(config), 0, 0) == PROJECTION_VIDEO_FATAL);
    assert(carplay_fusion_init(800, 480) == PROJECTION_OK);
    video.width = 800;
    video.height = 480;
    assert(pthread_create(&video.presenter, NULL, present_loop, NULL) == 0);
    video.presenter_started = true;
    video.running = true;
    video.waiting_idr = true;
    projection_video_session(true);
    assert(projection_video_submit(false, NULL, sizeof(idr), 0, 0) == PROJECTION_VIDEO_FATAL);
    assert(projection_video_submit(false, idr, 0, 0, 0) == PROJECTION_VIDEO_FATAL);
    assert(projection_video_submit(false, idr, sizeof(idr), UINT64_MAX, 0) == PROJECTION_VIDEO_FATAL);
    test_fences();
    test_fusion();
    struct mpp_decoder decoder = { .first_fd = 50 };
    assert(present(&decoder, &video.held, &video.pending) == DEC_OK);
    expect("add50 add51 add52 layer50 vsync0");
    video.retained_decoder = &decoder;
    video.running = false;
    video.failed = true;
    fail_disable = true;
    assert(projection_video_stop() == PROJECTION_EIO);
    expect("layer0");
    assert(video.held.owner == &decoder && !decoder.destroyed && video.frames[0].bytes);
    fail_disable = false;
    assert(projection_video_stop() == PROJECTION_OK);
    expect("layer0 vsync0 rm52 rm51 rm50 put50 destroy50");
    assert(!video.frames[0].bytes && !video.failed && !projection_video_visible());
    assert(projection_video_stop() == PROJECTION_OK);
    expect("");
    return 0;
}
