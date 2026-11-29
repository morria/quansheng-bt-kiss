/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * acars_hub — the one place ACARS messages live in the firmware: fed from
 * the USB receive path, read by the web server and the BLE text service.
 * A mutex guards the store; callers get copies.
 */
#ifndef ACARS_HUB_H
#define ACARS_HUB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "acars.h"

void acars_hub_init(void);

/* USB driver task: every byte the radio sends (KISS bytes are ignored). */
void acars_hub_feed(const uint8_t *data, size_t len);

/* Copy the oldest message with seq > after into *out. */
bool acars_hub_next(uint32_t after, acars_msg_t *out);
uint32_t acars_hub_last_seq(void);
uint32_t acars_hub_rejected(void);

#endif /* ACARS_HUB_H */
