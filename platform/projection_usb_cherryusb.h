/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include "usbh_core.h"

/* CherryUSB carries the next DATA PID in urb.data_toggle, not in the
 * endpoint descriptor. This state outlives each owned DMA transaction. */
struct usb_bulk_state
{
    bool (*attached)(struct usbh_hubport *port);
    uint8_t data_toggle;
    uint32_t generation;
    /* Persistent across attachment generations; never shares the EP0 lock. */
    usb_osal_mutex_t mutex;
};

int projection_usb_transfer(struct usbh_hubport *hport,
                            const struct usb_endpoint_descriptor *endpoint,
                            const struct usb_setup_packet *setup, void *data,
                            size_t length, uint32_t timeout_ms,
                            struct usb_bulk_state *pipe, uint32_t generation, bool wait_for_retirement);
bool projection_usb_read_config(struct usbh_hubport *hport, uint8_t index,
                                uint8_t *buffer, size_t capacity,
                                uint16_t *total_length, bool wait_for_retirement);
