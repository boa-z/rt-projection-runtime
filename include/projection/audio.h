/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

/* Interleaved signed 16-bit little-endian PCM. */
typedef struct
{
    uint32_t sample_rate;
    uint8_t channels, stream_slot;
} projection_pcm_format_t;
