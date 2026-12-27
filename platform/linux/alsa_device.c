/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "alsa_device.h"
#include <stdatomic.h>

static atomic_uint local_volume = 100;
static atomic_bool mic_muted;

void demo_audio_set_local_volume(unsigned percent)
{
    atomic_store(&local_volume, percent);
}

void demo_audio_set_mic_muted(bool muted)
{
    atomic_store(&mic_muted, muted);
}

snd_pcm_t *projection_alsa_open(const char *name, snd_pcm_stream_t direction, unsigned rate, unsigned channels, unsigned latency_us, int *error)
{
    snd_pcm_t *pcm;
    int result = snd_pcm_open(&pcm, name, direction, SND_PCM_NONBLOCK);
    if (result >= 0)
    {
        result = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                                    channels, rate, 1, latency_us);
        if (result == 0)
            return pcm;
        snd_pcm_close(pcm);
    }

    if (error)
        *error = result;
    return NULL;
}

unsigned projection_alsa_volume(void)
{
    return atomic_load(&local_volume);
}

bool projection_alsa_mic_muted(void)
{
    return atomic_load(&mic_muted);
}
