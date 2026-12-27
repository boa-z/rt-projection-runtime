/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
/* Pin backend state for the board diagnostic command. */
bool video_read_enter(void);
void video_read_leave(void);
