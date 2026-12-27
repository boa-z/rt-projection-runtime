/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/* Preserve the numeric contract of existing receiver callers. */
enum
{
    PROJECTION_OK = 0,
    PROJECTION_EIO = -1,
    PROJECTION_EINVAL = -2,
    PROJECTION_ENOTSUP = -3,
    PROJECTION_ETIMEDOUT = -4,
    PROJECTION_ENOMEM = -5,
    PROJECTION_ENOENT = -6,
    PROJECTION_ESTATE = -7
};
