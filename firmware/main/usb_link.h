/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * usb_link — USB host side: finds the radio (CDC-ACM 36B7:FFFF), opens it,
 * asserts DTR, feeds received bytes to the bridge, and keeps the link alive
 * through the two failures seen on this radio:
 *   - an IN transfer error (the radio masks interrupts while it transmits,
 *     and RF on the cable corrupts packets): the Espressif driver stops
 *     polling the endpoint, so it is flushed, cleared, resubmitted and DTR is
 *     asserted again;
 *   - a USB reset / re-enumeration (the radio's `re` counter): the device is
 *     closed and reopened.
 */
#ifndef USB_LINK_H
#define USB_LINK_H

#include <stddef.h>
#include <stdint.h>

#include "bridge.h"
#include "esp_err.h"

typedef struct {
    uint32_t opens;            /* successful opens                         */
    uint32_t disconnects;      /* device left the bus                      */
    uint32_t errors;           /* CDC transfer errors reported             */
    uint32_t recoveries;       /* endpoint restarted in place              */
    uint32_t recovery_failures;
    uint32_t full_reopens;     /* errors that needed close + reopen        */
    uint16_t vid, pid;         /* of the open device                       */
} usb_link_stats_t;

esp_err_t usb_link_start(bridge_t *bridge);

/* bridge_ops_t.usb_tx */
int usb_link_op_tx(void *ctx, const uint8_t *data, size_t len);

void usb_link_get_stats(usb_link_stats_t *out);

#endif /* USB_LINK_H */
