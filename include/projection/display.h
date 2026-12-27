/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint16_t x, y, width, height;
} projection_display_rect_t;

typedef struct
{
    uint16_t x, y;
    bool down;
} projection_touch_contact_t;

enum
{
    PROJECTION_DEFAULT_CONTACTS = 2,
    PROJECTION_TOUCH_CONTACTS = 5,
    PROJECTION_TOUCH_DOWN = 1,
    PROJECTION_TOUCH_MOVE = 2,
    PROJECTION_TOUCH_UP = 3
};

/* Aspect fit and inverse touch mapping, adapted from rt-carplay display.c. */
static inline bool projection_rect_valid(const projection_display_rect_t *r)
{
    return r != NULL && r->width != 0U && r->height != 0U &&
           (uint32_t)r->x + r->width <= UINT16_MAX &&
           (uint32_t)r->y + r->height <= UINT16_MAX;
}

static inline bool projection_display_fit(const projection_display_rect_t *viewport, uint16_t source_width,
                                          uint16_t source_height, projection_display_rect_t *destination)
{
    if (!projection_rect_valid(viewport) || !source_width || !source_height || !destination)
        return false;
    projection_display_rect_t fit = *viewport;
    if ((uint32_t)viewport->width * source_height <=
        (uint32_t)viewport->height * source_width)
    {
        fit.height = (uint16_t)((uint32_t)viewport->width * source_height / source_width);
    }
    else
    {
        fit.width = (uint16_t)((uint32_t)viewport->height * source_width / source_height);
    }
    if (!fit.width || !fit.height)
        return false;
    fit.x += (uint16_t)((viewport->width - fit.width) / 2U);
    fit.y += (uint16_t)((viewport->height - fit.height) / 2U);
    *destination = fit;
    return true;
}

static inline bool projection_display_map_point(const projection_display_rect_t *r,
                                                uint16_t width, uint16_t height,
                                                uint16_t x, uint16_t y, uint16_t *out_x, uint16_t *out_y)
{
    if (!projection_rect_valid(r) || !width || !height || !out_x || !out_y ||
        x < r->x || y < r->y || (uint32_t)x >= (uint32_t)r->x + r->width ||
        (uint32_t)y >= (uint32_t)r->y + r->height)
        return false;
    *out_x = (uint16_t)((uint32_t)(x - r->x) * width / r->width);
    *out_y = (uint16_t)((uint32_t)(y - r->y) * height / r->height);
    return true;
}
