/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "projection/rtthread_owner.h"
#include <rtconfig.h>
#include <stdatomic.h>
#include <limits.h>
#ifdef RTCARPLAY_AUTO_CONNECT
#include "connection_manager.h"
#endif

/* Reserve while suspending/resuming discovery. A delayed release must never
 * resume discovery over another provider's active session. */
static atomic_uint owner;
static unsigned generation;

unsigned projection_owner_acquire(void)
{
    unsigned idle = 0;
    if (!atomic_compare_exchange_strong(&owner, &idle, UINT_MAX))
        return 0;
#ifdef RTCARPLAY_AUTO_CONNECT
    if (!carplay_connection_maintenance_acquire())
    {
        atomic_store(&owner, 0);
        return 0;
    }
#endif
    if (++generation == UINT_MAX)
        generation = 1;
    unsigned token = generation;
    atomic_store(&owner, token);
    return token;
}

void projection_owner_release(unsigned token)
{
    if (!token || token == UINT_MAX || !atomic_compare_exchange_strong(&owner, &token, UINT_MAX))
        return;
#ifdef RTCARPLAY_AUTO_CONNECT
    carplay_connection_maintenance_release();
#endif
    atomic_store(&owner, 0);
}
