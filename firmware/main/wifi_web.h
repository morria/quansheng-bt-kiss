/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * wifi_web — Wi-Fi access point (plus optional station) and the small HTTP
 * server behind the ACARS page:
 *   GET /                    the page (embedded web/index.html)
 *   GET /api/messages?since=N  JSON: messages with seq > N, oldest first
 *   GET /api/status          JSON: link state and counters
 */
#ifndef WIFI_WEB_H
#define WIFI_WEB_H

#include <stdbool.h>

#include "bridge.h"
#include "esp_err.h"

esp_err_t wifi_web_start(bridge_t *bridge);
/* Radio on/off without tearing the server down. Idempotent. */
void wifi_web_set_enabled(bool on);
bool wifi_web_enabled(void);

#endif /* WIFI_WEB_H */
