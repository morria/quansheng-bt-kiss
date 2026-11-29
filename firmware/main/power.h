/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * power — optional battery voltage (external divider, off by default: the
 * plain XIAO ESP32S3 has no battery sense pin) and optional idle deep sleep.
 */
#ifndef POWER_H
#define POWER_H
#include <stdint.h>
#include "bridge.h"

void power_start(bridge_t *bridge);
/* Last battery reading in mV, 0 when the feature is off or not read yet. */
uint32_t power_battery_mv(void);
/* Rough LiPo state of charge from resting voltage. */
uint8_t power_lipo_percent(uint32_t mv);
#endif
