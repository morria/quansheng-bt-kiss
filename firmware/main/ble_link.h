/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ble_link — NimBLE GATT server for the BLE-KISS API
 * (github.com/hessu/aprs-specs/blob/master/BLE-KISS-API.md), the profile
 * the Mobilinkd TNC3/TNC4 use:
 *
 *   service 00000001-ba2a-46c9-ae49-01b0961f68bb
 *   TX      00000002-...  app -> TNC   write, write without response
 *   RX      00000003-...  TNC -> app   notify, read
 */
#ifndef BLE_LINK_H
#define BLE_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bridge.h"
#include "esp_err.h"

esp_err_t ble_link_start(bridge_t *bridge);

/* bridge_ops_t.ble_notify */
int ble_link_op_notify(void *ctx, const uint8_t *data, size_t len);

/* Nordic UART text channel (ACARS lines, command replies). notify: 0 sent,
 * <0 try later. */
bool ble_link_text_subscribed(void);
int ble_link_text_notify(const uint8_t *data, size_t len);

/* Bytes the phone writes to the UART service, as they arrive. Called on the
 * NimBLE host task (small stack): hand them on, do no work there. A call
 * with len 0 means the phone disconnected. */
typedef void (*ble_link_text_rx_cb)(const uint8_t *data, size_t len);
void ble_link_set_text_rx(ble_link_text_rx_cb cb);

/* Battery Service level (0..100); no-op unless CONFIG_QBK_BATTERY_ADC. */
void ble_link_set_battery(uint8_t percent);

#endif /* BLE_LINK_H */
