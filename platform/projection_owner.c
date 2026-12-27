/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "projection/rtthread_owner.h"
#include <stddef.h>
#include <stdatomic.h>
#include <limits.h>

/* Reserve while suspending/resuming discovery. A delayed release must never
 * resume discovery over another provider's active session. */
static atomic_uint owner;
static unsigned generation;
static projection_owner_policy_t policy;

bool projection_owner_set_policy(const projection_owner_policy_t *next)
{
    if (next && (!next->suspend || !next->resume))
        return false;
    unsigned idle = 0;
    if (!atomic_compare_exchange_strong(&owner, &idle, UINT_MAX))
        return false;
    policy = next ? *next : (projection_owner_policy_t){ 0 };
    atomic_store(&owner, 0);
    return true;
}

unsigned projection_owner_acquire(void)
{
    unsigned idle = 0;
    if (!atomic_compare_exchange_strong(&owner, &idle, UINT_MAX))
        return 0;
    if (policy.suspend && !policy.suspend(policy.context))
    {
        atomic_store(&owner, 0);
        return 0;
    }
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
    if (policy.resume)
        policy.resume(policy.context);
    atomic_store(&owner, 0);
}
