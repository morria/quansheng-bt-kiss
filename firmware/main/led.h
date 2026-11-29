/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LED_H
#define LED_H
#include "bridge.h"
/* XIAO ESP32S3 user LED: GPIO21, active low (Seeed wiki).
 *   one short flash / 2 s     nothing connected
 *   two short flashes / 2 s   radio on USB, no phone
 *   long flash / 2 s          phone connected, no radio
 *   solid                     radio + phone: bridge live
 *   flicker                   traffic                                  */
void led_start(bridge_t *bridge);
void led_off(void);
#endif
