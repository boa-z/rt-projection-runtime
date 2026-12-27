/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include "projection_clock.h"
#include <errno.h>
#include <time.h>

uint64_t projection_now_us(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000U + now.tv_nsec / 1000U;
}

uint64_t projection_now_ms(void)
{
    return projection_now_us() / 1000U;
}

void projection_sleep_ms(unsigned milliseconds)
{
    struct timespec delay = { milliseconds / 1000U, (milliseconds % 1000U) * 1000000L };
    while (nanosleep(&delay, &delay) < 0 && errno == EINTR)
        continue;
}
