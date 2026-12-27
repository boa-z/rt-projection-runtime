/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "../include/projection/entropy.h"

/* Keep arrival timestamps and the video worker in the same time domain.
 * Extend the same clock across tick rollover for standalone USB deadlines. */
uint64_t projection_now_us(void);
