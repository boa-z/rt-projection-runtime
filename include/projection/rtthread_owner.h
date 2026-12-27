/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/* Acquire before opening shared transports, display and input. Zero means
 * busy. Stop all callbacks and media workers before releasing the token.
 * Call from a worker thread. Suspending the connection manager can block. */
unsigned projection_owner_acquire(void);
void projection_owner_release(unsigned token);
