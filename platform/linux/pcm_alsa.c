/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "alsa_device.h"
#include "linux_demo.h"
#include "projection_clock.h"
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

enum
{
    MIC_BLOCK_FRAMES = 320,
    MIC_BLOCK_COUNT = 4
};
static struct
{
    uint8_t blocks[MIC_BLOCK_COUNT][MIC_BLOCK_FRAMES * 2];
    uint64_t timestamps[MIC_BLOCK_COUNT];
    atomic_uint produced, consumed;
    atomic_bool failed;
} pcm_input;
static struct
{
    snd_pcm_t *device;
    pthread_t worker;
    atomic_bool stopping;
    bool running;
} microphone;

static void *capture(void *context)
{
    (void)context;
    const size_t frames = MIC_BLOCK_FRAMES;
    int16_t samples[MIC_BLOCK_FRAMES];
    size_t offset = 0;
    while (!atomic_load(&microphone.stopping))
    {
        unsigned produced = atomic_load(&pcm_input.produced);
        if (produced - atomic_load(&pcm_input.consumed) == MIC_BLOCK_COUNT)
        {
            projection_sleep_ms(2);
            continue;
        }
        snd_pcm_sframes_t got = snd_pcm_readi(microphone.device, samples + offset, frames - offset);
        if (got <= 0)
        {
            if (got == 0 || got == -EAGAIN)
                snd_pcm_wait(microphone.device, 20);
            else
            {
                if (snd_pcm_recover(microphone.device, (int)got, 1) < 0)
                {
                    atomic_store(&pcm_input.failed, true);
                    break;
                }
                offset = 0;
            }
            continue;
        }
        offset += (size_t)got;
        if (offset == frames)
        {
            if (projection_alsa_mic_muted())
                memset(samples, 0, sizeof(samples));
            unsigned slot = produced % MIC_BLOCK_COUNT;
            memcpy(pcm_input.blocks[slot], samples, sizeof(pcm_input.blocks[slot]));
            pcm_input.timestamps[slot] = projection_now_us();
            atomic_store(&pcm_input.produced, produced + 1);
            offset = 0;
        }
    }
    return NULL;
}

bool demo_pcm_mic_open(const char *name)
{
    microphone.device = projection_alsa_open(name, SND_PCM_STREAM_CAPTURE, 16000, 1, 40000, NULL);
    if (microphone.device && snd_pcm_type(microphone.device) == SND_PCM_TYPE_NULL)
    {
        snd_pcm_close(microphone.device);
        microphone.device = NULL;
    }
    return microphone.device != NULL;
}

bool demo_pcm_mic_active(bool open)
{
    if (open)
    {
        if (!microphone.device || microphone.running || snd_pcm_prepare(microphone.device) < 0)
            return false;
        atomic_store(&pcm_input.consumed, 0);
        atomic_store(&pcm_input.produced, 0);
        atomic_store(&pcm_input.failed, false);
        atomic_store(&microphone.stopping, false);
        microphone.running = pthread_create(&microphone.worker, NULL, capture, NULL) == 0;
        return microphone.running;
    }
    if (microphone.running)
    {
        atomic_store(&microphone.stopping, true);
        pthread_join(microphone.worker, NULL);
        microphone.running = false;
        return snd_pcm_drop(microphone.device) >= 0;
    }
    return true;
}

int demo_pcm_mic_next(const uint8_t **bytes, uint64_t *timestamp)
{
    if (!microphone.running)
        return 0;
    if (atomic_load(&pcm_input.failed))
        return -1;
    unsigned consumed = atomic_load(&pcm_input.consumed);
    if (consumed == atomic_load(&pcm_input.produced))
        return 0;
    unsigned slot = consumed % MIC_BLOCK_COUNT;
    if (projection_alsa_mic_muted())
        memset(pcm_input.blocks[slot], 0, sizeof(pcm_input.blocks[slot]));
    *bytes = pcm_input.blocks[slot];
    *timestamp = pcm_input.timestamps[slot];
    return sizeof(pcm_input.blocks[slot]);
}

void demo_pcm_mic_consume(void)
{
    atomic_fetch_add(&pcm_input.consumed, 1);
}

void demo_pcm_mic_close(void)
{
    demo_pcm_mic_active(false);
    if (microphone.device)
        snd_pcm_close(microphone.device);
    microphone.device = NULL;
}

/* The three PCM services have independent stop and backpressure boundaries.
 * Mix at 48 kHz. Navigation and speech arrive as 16 kHz mono. */
enum
{
    LANES = 3,
    CAPACITY = 65536,
    PERIOD = 480
};
typedef struct
{
    int16_t samples[CAPACITY][2];
    unsigned first, count;
    int16_t previous;
    bool primed;
} pcm_lane_t;

static struct
{
    pthread_mutex_t lock;
    pthread_t thread;
    pcm_lane_t *lanes;
    const char *name;
    atomic_bool stop, mute;
} output = { .lock = PTHREAD_MUTEX_INITIALIZER };

void projection_pcm_stop_lane(unsigned slot)
{
    pthread_mutex_lock(&output.lock);
    if (output.lanes && slot < LANES)
    {
        output.lanes[slot].count = 0;
        output.lanes[slot].primed = false;
    }
    pthread_mutex_unlock(&output.lock);
}

void projection_pcm_mute(bool muted)
{
    atomic_store(&output.mute, muted);
}

static void append_pcm(pcm_lane_t *lane, const uint8_t *data, size_t frames, bool stereo)
{
    for (size_t i = 0; i < frames; ++i)
    {
        unsigned next = (lane->first + lane->count) % CAPACITY;
        if (stereo)
        {
            memcpy(lane->samples[next], data + i * 4, 4);
            ++lane->count;
            continue;
        }
        int16_t value;
        memcpy(&value, data + i * 2, 2);
        if (!lane->primed)
            lane->previous = value;
        for (int step = 1; step <= 3; ++step)
        {
            int sample = lane->previous + (value - lane->previous) * step / 3;
            lane->samples[next][0] = lane->samples[next][1] = (int16_t)sample;
            next = (next + 1) % CAPACITY;
        }
        lane->primed = true;
        lane->previous = value;
        lane->count += 3;
    }
}

bool projection_pcm_queue(const projection_pcm_format_t *format, const uint8_t *data, size_t size,
                          const volatile sig_atomic_t *stop)
{
    if (!format || !data || !size || size > 32768 || format->stream_slot >= LANES)
        return false;
    bool stereo = format->channels == 2 && format->sample_rate == 48000;
    if (!stereo && (format->channels != 1 || format->sample_rate != 16000))
        return false;
    unsigned stride = stereo ? 4 : 2;
    if (size % stride)
        return false;
    size_t frames = size / stride;
    uint64_t deadline = projection_now_ms() + 500;
    do
    {
        pthread_mutex_lock(&output.lock);
        if (!output.lanes)
        {
            pthread_mutex_unlock(&output.lock);
            return false;
        }
        pcm_lane_t *lane = &output.lanes[format->stream_slot];
        bool space = CAPACITY - lane->count >= frames * (stereo ? 1 : 3);
        if (space)
            append_pcm(lane, data, frames, stereo);
        pthread_mutex_unlock(&output.lock);
        if (space)
            return true;
        projection_sleep_ms(4);
    } while (!*stop && projection_now_ms() < deadline);
    return false;
}

static unsigned mix_period(int16_t *samples)
{
    int32_t mix[PERIOD * 2] = { 0 };
    unsigned frames = 0;
    pthread_mutex_lock(&output.lock);
    for (unsigned i = 0; i < LANES; ++i)
    {
        pcm_lane_t *lane = &output.lanes[i];
        unsigned take = lane->count < PERIOD ? lane->count : PERIOD;
        for (unsigned j = 0; j < take; ++j)
        {
            mix[j * 2] += lane->samples[lane->first][0];
            mix[j * 2 + 1] += lane->samples[lane->first][1];
            lane->first = (lane->first + 1) % CAPACITY;
        }
        lane->count -= take;
        if (take > frames)
            frames = take;
    }
    pthread_mutex_unlock(&output.lock);
    int volume = atomic_load(&output.mute) ? 0 : (int)projection_alsa_volume();
    for (unsigned i = 0; i < frames * 2; ++i)
    {
        int value = mix[i] * volume / 100;
        samples[i] = value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN
                                                                       : (int16_t)value;
    }
    return frames;
}

static void *play(void *unused)
{
    (void)unused;
    snd_pcm_t *pcm = NULL;
    int16_t samples[PERIOD * 2];
    unsigned offset = 0, frames = 0;
    uint64_t last = 0;
    while (!atomic_load(&output.stop))
    {
        if (offset == frames)
        {
            frames = mix_period(samples);
            offset = 0;
        }
        if (!frames)
        {
            uint64_t idle = projection_now_ms() - last;
            if (pcm && idle >= 30 && snd_pcm_state(pcm) == SND_PCM_STATE_PREPARED)
                snd_pcm_start(pcm);
            if (pcm && idle >= 250)
            {
                snd_pcm_close(pcm);
                pcm = NULL;
            }
            projection_sleep_ms(4);
            continue;
        }
        if (!pcm)
            pcm = projection_alsa_open(output.name, SND_PCM_STREAM_PLAYBACK, 48000, 2, 40000, NULL);
        if (!pcm)
        {
            projection_sleep_ms(50);
            continue;
        }
        snd_pcm_sframes_t written = snd_pcm_writei(pcm, samples + offset * 2, frames - offset);
        if (written > 0)
        {
            offset += (unsigned)written;
            last = projection_now_ms();
        }
        else if (!written || written == -EAGAIN)
            snd_pcm_wait(pcm, 20);
        else if (snd_pcm_recover(pcm, (int)written, 1) < 0)
        {
            snd_pcm_close(pcm);
            pcm = NULL;
            projection_sleep_ms(20);
        }
    }
    if (pcm)
        snd_pcm_close(pcm);
    return NULL;
}

bool projection_pcm_open(const char *name)
{
    if (output.lanes)
        return false;
    snd_pcm_t *probe;
    if (snd_pcm_open(&probe, name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0)
    {
        fprintf(stderr, "projection: ALSA playback unavailable on %s\n", name);
        return false;
    }
    snd_pcm_close(probe);
    output.name = name;
    output.lanes = calloc(LANES, sizeof(*output.lanes));
    atomic_store(&output.stop, false);
    atomic_store(&output.mute, false);
    if (output.lanes && pthread_create(&output.thread, NULL, play, NULL) == 0)
        return true;
    free(output.lanes);
    output.lanes = NULL;
    return false;
}

void projection_pcm_close(void)
{
    if (!output.lanes)
        return;
    atomic_store(&output.stop, true);
    pthread_join(output.thread, NULL);
    pthread_mutex_lock(&output.lock);
    free(output.lanes);
    output.lanes = NULL;
    pthread_mutex_unlock(&output.lock);
}
