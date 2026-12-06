/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * textcmd — text commands a phone sends on the BLE UART service.
 *
 * One command per line, ended by CR or LF; command words in either case:
 *
 *   SET <unix time ms> <latitude> <longitude> <altitude m>
 *       set the clock, store the position and turn the feed on
 *   FEED on|off     start or stop feeding time and position to the radio
 *   CLEAR           erase the stored position
 *   STATUS          report the bridge's state
 *
 * Latitude and longitude are decimal degrees (north and east positive),
 * altitude is metres above sea level. Example, Greenwich Observatory:
 *
 *   SET 1796470238000 51.4779 -0.0015 46
 *
 * Pure C: the line assembler and the parser use no floating point, no locale
 * and no ESP-IDF calls, so they are tested on the host.
 */
#ifndef TEXTCMD_H
#define TEXTCMD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXTCMD_LINE_MAX 96 /* longest line taken, without its CR / LF */

typedef struct {
    char buf[TEXTCMD_LINE_MAX + 1];
    size_t len;
    bool overflow; /* the line in progress is too long: skip to its end */
    bool ready;    /* buf holds a returned line: start afresh on next byte */
} textcmd_line_t;

typedef enum {
    TEXTCMD_LINE_NONE = 0, /* nothing complete yet                        */
    TEXTCMD_LINE_READY,    /* l->buf holds a NUL-terminated line          */
    TEXTCMD_LINE_TOO_LONG, /* a line longer than TEXTCMD_LINE_MAX ended   */
} textcmd_line_result_t;

void textcmd_line_init(textcmd_line_t *l);
/* Feed one received byte. Empty lines (CR LF pairs) are skipped. The line in
 * l->buf stays valid until the next call. */
textcmd_line_result_t textcmd_line_feed(textcmd_line_t *l, uint8_t b);

typedef struct {
    int64_t unix_ms;
    int32_t lat_e7; /* degrees * 1e7 */
    int32_t lon_e7;
    int32_t alt_dm; /* metres * 10   */
} textcmd_set_t;

typedef enum {
    TEXTCMD_OK = 0,
    TEXTCMD_ERR_UNKNOWN, /* not a command we know                */
    TEXTCMD_ERR_USAGE,   /* SET with the wrong number of fields  */
    TEXTCMD_ERR_TIME,
    TEXTCMD_ERR_LAT,
    TEXTCMD_ERR_LON,
    TEXTCMD_ERR_ALT,
    TEXTCMD_ERR_FEED,    /* FEED without exactly on or off       */
    TEXTCMD_ERR_ARGS,    /* STATUS or CLEAR given an argument    */
} textcmd_err_t;

typedef enum {
    TEXTCMD_SET = 0,
    TEXTCMD_FEED,
    TEXTCMD_CLEAR,
    TEXTCMD_STATUS,
} textcmd_kind_t;

typedef struct {
    textcmd_kind_t kind;
    textcmd_set_t set; /* TEXTCMD_SET  */
    bool feed_on;      /* TEXTCMD_FEED */
} textcmd_t;

/* Parse one line. *out is written only on TEXTCMD_OK. */
textcmd_err_t textcmd_parse(const char *line, textcmd_t *out);
/* The SET line alone; TEXTCMD_ERR_UNKNOWN for any other command. */
textcmd_err_t textcmd_parse_set(const char *line, textcmd_set_t *out);
/* Short text for the reply line, e.g. "bad latitude". Never NULL. */
const char *textcmd_err_text(textcmd_err_t e);

#endif /* TEXTCMD_H */
