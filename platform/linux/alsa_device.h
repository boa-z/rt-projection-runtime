/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <alsa/asoundlib.h>
#include <stdbool.h>
unsigned projection_alsa_volume(void);
bool projection_alsa_mic_muted(void);
snd_pcm_t *projection_alsa_open(const char *name, snd_pcm_stream_t direction, unsigned rate, unsigned channels, unsigned latency_us, int *error);
