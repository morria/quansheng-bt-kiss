/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "nmea_build.h"

#include <string.h>

/* ---- time ---------------------------------------------------------------- */

void nmea_utc_from_unix(int64_t unix_s, nmea_utc_t *out)
{
    int64_t days = unix_s / 86400;
    int64_t rem = unix_s % 86400;
    if (rem < 0) {
        rem += 86400;
        days--;
    }
    out->hour = (uint8_t)(rem / 3600);
    out->min = (uint8_t)(rem % 3600 / 60);
    out->sec = (uint8_t)(rem % 60);

    /* Days since 1970-01-01 to a civil date (Howard Hinnant's algorithm). */
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    out->day = (uint8_t)(doy - (153 * mp + 2) / 5 + 1);
    out->month = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
    out->year = (uint16_t)(y + (out->month <= 2));
}

/* ---- sentence building --------------------------------------------------- */

typedef struct {
    char *out;
    size_t cap, n;
    bool overflow;
} sb_t;

static void put(sb_t *b, char c)
{
    if (b->n + 1 >= b->cap) {      /* keep room for the NUL */
        b->overflow = true;
        return;
    }
    b->out[b->n++] = c;
}

static void puts_(sb_t *b, const char *s)
{
    while (*s) {
        put(b, *s++);
    }
}

/* `v` in decimal, zero padded to `width` digits. */
static void putn(sb_t *b, uint32_t v, int width)
{
    char tmp[10];
    int k = 0;
    do {
        tmp[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && k < 10);
    while (k < width) {
        tmp[k++] = '0';
    }
    while (k) {
        put(b, tmp[--k]);
    }
}

/* ddmm.mmmm,H or dddmm.mmmm,H */
static bool put_coord(sb_t *b, int32_t e7, bool lon)
{
    uint32_t a = e7 < 0 ? (uint32_t)(-(int64_t)e7) : (uint32_t)e7;
    if (a > (lon ? 1800000000u : 900000000u)) {
        return false;
    }
    uint32_t deg = a / 10000000u;
    /* fraction of a degree (1e-7) -> minutes x 1e4, rounded */
    uint32_t min_e4 = (uint32_t)(((uint64_t)(a % 10000000u) * 60u + 500u) /
                                 1000u);
    if (min_e4 >= 600000u) {       /* rounded up to 60.0000 */
        min_e4 = 0;
        deg++;
    }
    putn(b, deg, lon ? 3 : 2);
    putn(b, min_e4 / 10000u, 2);
    put(b, '.');
    putn(b, min_e4 % 10000u, 4);
    put(b, ',');
    put(b, e7 < 0 ? (lon ? 'W' : 'S') : (lon ? 'E' : 'N'));
    return true;
}

static void put_time(sb_t *b, const nmea_utc_t *t)
{
    putn(b, t->hour, 2);
    putn(b, t->min, 2);
    putn(b, t->sec, 2);
}

uint8_t nmea_checksum(const char *body, size_t len)
{
    uint8_t x = 0;
    for (size_t i = 0; i < len; i++) {
        x ^= (uint8_t)body[i];
    }
    return x;
}

static size_t finish(sb_t *b)
{
    static const char hex[] = "0123456789ABCDEF";
    uint8_t x = nmea_checksum(b->out + 1, b->n - 1);
    put(b, '*');
    put(b, hex[x >> 4]);
    put(b, hex[x & 15]);
    if (b->overflow || b->n > NMEA_MAX) {
        return 0;
    }
    b->out[b->n] = '\0';
    return b->n;
}

size_t nmea_rmc(char *out, size_t cap, const nmea_utc_t *t,
                const nmea_pos_t *p)
{
    sb_t b = { out, cap, 0, false };
    puts_(&b, "$GPRMC,");
    put_time(&b, t);
    puts_(&b, ",A,");
    if (!put_coord(&b, p->lat_e7, false)) {
        return 0;
    }
    put(&b, ',');
    if (!put_coord(&b, p->lon_e7, true)) {
        return 0;
    }
    puts_(&b, ",0.0,0.0,");        /* stationary: speed, course */
    putn(&b, t->day, 2);
    putn(&b, t->month, 2);
    putn(&b, t->year % 100u, 2);
    puts_(&b, ",,,A");
    return finish(&b);
}

size_t nmea_gga(char *out, size_t cap, const nmea_utc_t *t,
                const nmea_pos_t *p)
{
    sb_t b = { out, cap, 0, false };
    puts_(&b, "$GPGGA,");
    put_time(&b, t);
    put(&b, ',');
    if (!put_coord(&b, p->lat_e7, false)) {
        return 0;
    }
    put(&b, ',');
    if (!put_coord(&b, p->lon_e7, true)) {
        return 0;
    }
    /* quality 1 (a fix), 8 satellites, HDOP 1.0: a surveyed fixed point */
    puts_(&b, ",1,08,1.0,");
    uint32_t a = p->alt_dm < 0 ? (uint32_t)(-(int64_t)p->alt_dm)
                               : (uint32_t)p->alt_dm;
    if (p->alt_dm < 0) {
        put(&b, '-');
    }
    putn(&b, a / 10u, 1);
    put(&b, '.');
    putn(&b, a % 10u, 1);
    puts_(&b, ",M,0.0,M,,");
    return finish(&b);
}

/* ---- Maidenhead ---------------------------------------------------------- */

static int letter(char c, int count)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    return (c >= 'A' && c < 'A' + count) ? c - 'A' : -1;
}

static int digit(char c)
{
    return (c >= '0' && c <= '9') ? c - '0' : -1;
}

bool maidenhead_to_pos(const char *g, int32_t *lat_e7, int32_t *lon_e7)
{
    size_t n = strlen(g);
    if (n != 4 && n != 6 && n != 8) {
        return false;
    }
    int f0 = letter(g[0], 18), f1 = letter(g[1], 18);
    int s0 = digit(g[2]), s1 = digit(g[3]);
    if (f0 < 0 || f1 < 0 || s0 < 0 || s1 < 0) {
        return false;
    }
    /* work in units of 1e-7 degree from the south-west corner of the map */
    int64_t lon = (int64_t)f0 * 200000000 + (int64_t)s0 * 20000000;
    int64_t lat = (int64_t)f1 * 100000000 + (int64_t)s1 * 10000000;
    int64_t w = 20000000, h = 10000000;          /* square: 2 x 1 degrees */
    if (n >= 6) {
        int a = letter(g[4], 24), b = letter(g[5], 24);
        if (a < 0 || b < 0) {
            return false;
        }
        w /= 24;
        h /= 24;
        lon += a * w;
        lat += b * h;
    }
    if (n == 8) {
        int a = digit(g[6]), b = digit(g[7]);
        if (a < 0 || b < 0) {
            return false;
        }
        w /= 10;
        h /= 10;
        lon += a * w;
        lat += b * h;
    }
    *lon_e7 = (int32_t)(lon + w / 2 - 1800000000);
    *lat_e7 = (int32_t)(lat + h / 2 - 900000000);
    return true;
}

void maidenhead_from_pos(int32_t lat_e7, int32_t lon_e7, char *out)
{
    int64_t lon = (int64_t)lon_e7 + 1800000000;
    int64_t lat = (int64_t)lat_e7 + 900000000;
    if (lon < 0) lon = 0;
    if (lat < 0) lat = 0;
    if (lon >= 3600000000LL) lon = 3600000000LL - 1;
    if (lat >= 1800000000LL) lat = 1800000000LL - 1;
    out[0] = (char)('A' + lon / 200000000);
    out[1] = (char)('A' + lat / 100000000);
    lon %= 200000000;
    lat %= 100000000;
    out[2] = (char)('0' + lon / 20000000);
    out[3] = (char)('0' + lat / 10000000);
    lon %= 20000000;
    lat %= 10000000;
    out[4] = (char)('a' + lon * 24 / 20000000);
    out[5] = (char)('a' + lat * 24 / 10000000);
    out[6] = '\0';
}
