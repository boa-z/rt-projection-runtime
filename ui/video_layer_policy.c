/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_layer_policy.h"
#include <stdatomic.h>

/* External renderers own the physical layer. The launcher only routes input. */
static atomic_bool projected;

void carplay_launcher_video_event(bool active, void *context)
{
    (void)context;
    atomic_store(&projected, active);
}

bool carplay_launcher_video_is_active(void)
{
    return atomic_load(&projected);
}
