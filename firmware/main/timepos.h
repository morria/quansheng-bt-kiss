/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * timepos — the bridge's own time and position, fed to a radio that has no
 * GPS. For a Baofeng DM-1701 running RadioFoundry (USB 1FC9:0094) with
 * Position source = Computer and KISS on USB on, the bridge sends $GPRMC and
 * $GPGGA once a second inside KISS SetHardware 'N' frames, so the radio's
 * satellite tracker and APRS beacons have a position and a clock.
 *
 * Time comes from, in order: SNTP (when the bridge is on home Wi-Fi), the
 * phone (the web page posts its clock), then the ESP32's own clock carries
 * it on.
 * Position is a fixed point the phone sets on the web page; it is then kept
 * in NVS. No position is compiled in, and none is stored until it is set.
 * Nothing is sent until both the clock and the position have been set.
 */
#ifndef TIMEPOS_H
#define TIMEPOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum { TIMEPOS_NONE = 0, TIMEPOS_PHONE = 1, TIMEPOS_SNTP = 2 } timepos_src_t;

typedef struct {
    timepos_src_t src;       /* where the clock was last set from          */
    uint32_t set_age_s;      /* seconds since it was last set              */
    int64_t unix_s;          /* the bridge's idea of now; 0 while unset    */
    bool pos_set;            /* a position has been set from the phone     */
    int32_t lat_e7, lon_e7, alt_dm;  /* meaningful only when pos_set       */
    char grid[7];
    bool feed_on;            /* the setting                                */
    bool radio_takes_it;     /* the attached radio is one we feed          */
    bool feeding;            /* sentences are going out right now          */
    uint32_t sentences;      /* handed to the bridge since boot            */
} timepos_status_t;

void timepos_init(void);

/* bridge_ops_t.aux_frame: one KISS SetHardware 'N' frame when one is due. */
size_t timepos_aux_frame(void *ctx, uint8_t *out, size_t cap);

/* Set the clock. A phone never overrides a recent SNTP sync. False if the
 * value is implausible or was not taken. */
bool timepos_set_time_ms(int64_t unix_ms, timepos_src_t src);
/* Start SNTP; call once the station interface has an address. */
void timepos_sntp_start(void);

esp_err_t timepos_set_position(int32_t lat_e7, int32_t lon_e7, int32_t alt_dm);
/* Forget the position: erased from NVS, and feeding stops. */
esp_err_t timepos_clear_position(void);
void timepos_set_feed(bool on);
void timepos_get(timepos_status_t *out);

/* True while a radio we feed is attached and the clock has never been set:
 * the web page (the phone's way to set it) should stay reachable. */
bool timepos_wants_time(void);

#endif /* TIMEPOS_H */
