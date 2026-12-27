/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Return the final 00 00 01 of either Annex-B prefix. */
static inline const uint8_t *h264_find_start_code(const uint8_t *cursor, const uint8_t *end)
{
    while ((size_t)(end - cursor) >= 3U)
    {
        if (cursor[0] == 0x00 && cursor[1] == 0x00 && cursor[2] == 0x01)
        {
            return cursor;
        }
        ++cursor;
    }
    return NULL;
}

static inline bool h264_is_idr_start(const uint8_t *header, size_t available)
{
    /* first_mb_in_slice == 0 has a leading one in its Exp-Golomb code. */
    return available >= 2U && (header[0] & 31U) == 5U && (header[1] & 0x80U);
}

static inline bool h264_starts_idr(const uint8_t *data, size_t len)
{
    if (!data || len < 5)
        return false;
    const uint8_t *end = data + len;
    const uint8_t *start = h264_find_start_code(data, end);
    while (start != NULL && (size_t)(end - start) > 3U)
    {
        const uint8_t *header = start + 3U;
        unsigned type = header[0] & 31U;
        if (type >= 1U && type <= 5U)
            return h264_is_idr_start(header, (size_t)(end - header));
        start = h264_find_start_code(header, end);
    }
    return false;
}
