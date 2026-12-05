/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Build the two NMEA 0183 sentences a host can feed a radio running
 * RadioFoundry (position source "Computer"): RMC for date, time and
 * position, GGA for altitude. Also the helpers around them: UTC from a Unix
 * time, and Maidenhead locators. Pure C, host tested.
 *
 * The radio's parser (RadioFoundry core/position/nmea.c) wants: '$', a
 * 5-character address, a correct "*hh" checksum as the last three characters
 * (no CR LF inside a KISS frame), at most 88 characters, RMC status 'A', GGA
 * quality 1..8, coordinates as ddmm.mmmm / dddmm.mmmm with a hemisphere.
 */
#ifndef NMEA_BUILD_H
#define NMEA_BUILD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NMEA_MAX 88          /* the radio's limit, checksum included */

typedef struct {
    uint16_t year;           /* e.g. 2026 */
    uint8_t month, day;      /* 1..12, 1..31 */
    uint8_t hour, min, sec;
} nmea_utc_t;

typedef struct {
    int32_t lat_e7;          /* degrees x 1e7, north positive */
    int32_t lon_e7;          /* degrees x 1e7, east positive  */
    int32_t alt_dm;          /* metres x 10, above mean sea level */
} nmea_pos_t;

/* Unix seconds (UTC) to calendar fields. Valid for 1970..2099. */
void nmea_utc_from_unix(int64_t unix_s, nmea_utc_t *out);

/* "XOR of everything between '$' and '*'", as two upper-case hex digits. */
uint8_t nmea_checksum(const char *body, size_t len);

/* Each writes a NUL-terminated sentence without CR LF and returns its
 * length, or 0 if `cap` is too small or the position is out of range. */
size_t nmea_rmc(char *out, size_t cap, const nmea_utc_t *t,
                const nmea_pos_t *p);
size_t nmea_gga(char *out, size_t cap, const nmea_utc_t *t,
                const nmea_pos_t *p);

/* Maidenhead locator (4, 6 or 8 characters, any case) to the centre of
 * its square. False if it is not a locator. */
bool maidenhead_to_pos(const char *grid, int32_t *lat_e7, int32_t *lon_e7);
/* 6-character locator for a position; `out` needs 7 bytes. */
void maidenhead_from_pos(int32_t lat_e7, int32_t lon_e7, char *out);

#ifdef __cplusplus
}
#endif

#endif /* NMEA_BUILD_H */
