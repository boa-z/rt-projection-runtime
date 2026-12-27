/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
uint64_t projection_now_us(void);
uint64_t projection_now_ms(void);
void projection_sleep_ms(unsigned milliseconds);
