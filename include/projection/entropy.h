/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Fill the entire buffer from a secure entropy source, or fail closed. */
bool projection_random(uint8_t *output, size_t length);
