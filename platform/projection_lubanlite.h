/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

bool rtcp_lubanlite_random(uint8_t *output, size_t len);

/* Keep arrival timestamps and the video worker in the same time domain.
 * Extend the same clock across tick rollover for standalone USB deadlines. */
#ifdef RTCARPLAY_SDK_INTEGRATION
#include "rtcp/rtcp.h"
#include "rtcp_rtthread.h"
static inline uint64_t projection_now_us(void)
{
    return rtcp_os_rtthread.now_us();
}
#else
uint64_t projection_now_us(void);
#endif
