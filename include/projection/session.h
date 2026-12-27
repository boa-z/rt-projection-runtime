/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>

typedef enum
{
    PROJECTION_FOCUS_UNKNOWN,
    PROJECTION_FOCUS_PHONE,
    PROJECTION_FOCUS_HOST
} projection_focus_t;

typedef enum
{
    PROJECTION_APPEARANCE_AUTOMATIC,
    PROJECTION_APPEARANCE_LIGHT,
    PROJECTION_APPEARANCE_DARK
} projection_appearance_t;

typedef struct
{
    bool running, transport_connected, authenticated, session_established;
    bool input_ready, video_ready, audio_ready;
} projection_session_state_t;
