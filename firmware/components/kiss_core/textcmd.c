/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "textcmd.h"

#include <string.h>

void textcmd_line_init(textcmd_line_t *l)
{
    memset(l, 0, sizeof *l);
}

textcmd_line_result_t textcmd_line_feed(textcmd_line_t *l, uint8_t b)
{
    if (l->ready) {
        l->ready = false;
        l->len = 0;
    }
    if (b == '\r' || b == '\n') {
        if (l->overflow) {
            l->overflow = false;
            l->len = 0;
            return TEXTCMD_LINE_TOO_LONG;
        }
        if (l->len == 0) {
            return TEXTCMD_LINE_NONE; /* blank line, or the LF of a CR LF */
        }
        l->buf[l->len] = '\0';
        l->ready = true;
        return TEXTCMD_LINE_READY;
    }
    if (l->overflow) {
        return TEXTCMD_LINE_NONE;
    }
    if (l->len >= TEXTCMD_LINE_MAX) {
        l->overflow = true;
        return TEXTCMD_LINE_NONE;
    }
    l->buf[l->len++] = (char)b;
    return TEXTCMD_LINE_NONE;
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* Split in place-free fashion: tok[i] points into line, len[i] is its length.
 * Returns the number of tokens, or max + 1 when there are more. */
static size_t split(const char *line, const char *tok[], size_t len[],
                    size_t max)
{
    size_t n = 0;
    const char *p = line;
    while (*p) {
        while (is_space(*p)) {
            p++;
        }
        if (!*p) {
            break;
        }
        const char *start = p;
        while (*p && !is_space(*p)) {
            p++;
        }
        if (n == max) {
            return max + 1;
        }
        tok[n] = start;
        len[n] = (size_t)(p - start);
        n++;
    }
    return n;
}

/* Unsigned decimal integer, digits only, at most 15 of them. */
static bool parse_u64(const char *s, size_t n, int64_t *out)
{
    if (n == 0 || n > 15) {
        return false;
    }
    int64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (!is_digit(s[i])) {
            return false;
        }
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

/* Signed decimal with an optional fraction, to a fixed number of fraction
 * digits, rounded half away from zero: "-0.0015" with 7 digits -> -15000.
 * No exponent, no bare ".5", at most 6 integer digits. */
static bool parse_fixed(const char *s, size_t n, int frac_digits, int64_t *out)
{
    size_t i = 0;
    bool neg = false;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        neg = s[i] == '-';
        i++;
    }
    size_t int_start = i;
    int64_t v = 0;
    while (i < n && is_digit(s[i])) {
        v = v * 10 + (s[i] - '0');
        i++;
    }
    size_t int_digits = i - int_start;
    if (int_digits == 0 || int_digits > 6) {
        return false;
    }
    int taken = 0;
    bool round_up = false;
    if (i < n && s[i] == '.') {
        i++;
        if (i >= n) {
            return false; /* "51." */
        }
        while (i < n && is_digit(s[i])) {
            if (taken < frac_digits) {
                v = v * 10 + (s[i] - '0');
                taken++;
            } else if (taken == frac_digits) {
                round_up = s[i] >= '5';
                taken++;
            }
            i++;
        }
    }
    if (i != n) {
        return false; /* trailing junk, exponent, second dot */
    }
    for (int k = taken < frac_digits ? taken : frac_digits; k < frac_digits;
         k++) {
        v *= 10;
    }
    if (round_up) {
        v++;
    }
    *out = neg ? -v : v;
    return true;
}

/* Case-insensitive match of a token against an upper-case word. */
static bool is_word(const char *s, size_t n, const char *word)
{
    size_t i = 0;
    for (; i < n && word[i]; i++) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if (c != word[i]) {
            return false;
        }
    }
    return i == n && word[i] == '\0';
}

textcmd_err_t textcmd_parse_set(const char *line, textcmd_set_t *out)
{
    const char *tok[5];
    size_t len[5];
    size_t n = split(line, tok, len, 5);
    if (n == 0 || !is_word(tok[0], len[0], "SET")) {
        return TEXTCMD_ERR_UNKNOWN;
    }
    if (n != 5) {
        return TEXTCMD_ERR_USAGE;
    }
    int64_t ms, lat, lon, alt;
    /* Milliseconds since 1970: 13 digits from 2001 to 2286. A value in
     * seconds (10 digits) is the likely mistake and is refused. */
    if (!parse_u64(tok[1], len[1], &ms) || ms < 1000000000000LL ||
        ms > 9999999999999LL) {
        return TEXTCMD_ERR_TIME;
    }
    if (!parse_fixed(tok[2], len[2], 7, &lat) || lat < -900000000LL ||
        lat > 900000000LL) {
        return TEXTCMD_ERR_LAT;
    }
    if (!parse_fixed(tok[3], len[3], 7, &lon) || lon < -1800000000LL ||
        lon > 1800000000LL) {
        return TEXTCMD_ERR_LON;
    }
    if (!parse_fixed(tok[4], len[4], 1, &alt) || alt < -5000 ||
        alt > 100000) {
        return TEXTCMD_ERR_ALT;
    }
    out->unix_ms = ms;
    out->lat_e7 = (int32_t)lat;
    out->lon_e7 = (int32_t)lon;
    out->alt_dm = (int32_t)alt;
    return TEXTCMD_OK;
}

textcmd_err_t textcmd_parse(const char *line, textcmd_t *out)
{
    const char *tok[5];
    size_t len[5];
    size_t n = split(line, tok, len, 5);
    if (n == 0) {
        return TEXTCMD_ERR_UNKNOWN;
    }
    if (is_word(tok[0], len[0], "SET")) {
        textcmd_set_t set;
        textcmd_err_t e = textcmd_parse_set(line, &set);
        if (e == TEXTCMD_OK) {
            out->kind = TEXTCMD_SET;
            out->set = set;
        }
        return e;
    }
    if (is_word(tok[0], len[0], "FEED")) {
        bool on = n == 2 && is_word(tok[1], len[1], "ON");
        bool off = n == 2 && is_word(tok[1], len[1], "OFF");
        if (!on && !off) {
            return TEXTCMD_ERR_FEED;
        }
        out->kind = TEXTCMD_FEED;
        out->feed_on = on;
        return TEXTCMD_OK;
    }
    bool status = is_word(tok[0], len[0], "STATUS");
    if (status || is_word(tok[0], len[0], "CLEAR")) {
        if (n != 1) {
            return TEXTCMD_ERR_ARGS;
        }
        out->kind = status ? TEXTCMD_STATUS : TEXTCMD_CLEAR;
        return TEXTCMD_OK;
    }
    return TEXTCMD_ERR_UNKNOWN;
}

const char *textcmd_err_text(textcmd_err_t e)
{
    switch (e) {
    case TEXTCMD_OK:
        return "ok";
    case TEXTCMD_ERR_USAGE:
        return "usage: SET <unix ms> <lat> <lon> <alt m>";
    case TEXTCMD_ERR_TIME:
        return "bad time (Unix milliseconds)";
    case TEXTCMD_ERR_LAT:
        return "bad latitude (-90 to 90)";
    case TEXTCMD_ERR_LON:
        return "bad longitude (-180 to 180)";
    case TEXTCMD_ERR_ALT:
        return "bad altitude (-500 to 10000 m)";
    case TEXTCMD_ERR_FEED:
        return "usage: FEED on|off";
    case TEXTCMD_ERR_ARGS:
        return "this command takes no arguments";
    case TEXTCMD_ERR_UNKNOWN:
    default:
        return "unknown command";
    }
}
