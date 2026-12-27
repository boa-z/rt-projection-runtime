/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>

/* Install before starting discovery. The policy is copied, context is borrowed
 * until replacement. NULL clears it. Replacement is rejected while reserved.
 * A failed suspend must undo its own partial work. No recursive ownership. */
typedef struct
{
    bool (*suspend)(void *context);
    void (*resume)(void *context);
    void *context;
} projection_owner_policy_t;

bool projection_owner_set_policy(const projection_owner_policy_t *policy);

/* Acquire before opening shared transports, display and input. Zero means
 * busy. Stop all callbacks and media workers before releasing the token.
 * Call from a worker thread. Suspending the connection manager can block. */
unsigned projection_owner_acquire(void);
void projection_owner_release(unsigned token);
