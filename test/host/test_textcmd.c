/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "textcmd.h"
#include "t.h"

/* Positions here are public landmarks, never a real station's. */

static textcmd_err_t parse(const char *s, textcmd_set_t *o)
{
    return textcmd_parse_set(s, o);
}

static void set_ok(void)
{
    textcmd_set_t s = { 0 };
    CHECK_EQ(parse("SET 1796470238000 51.4779 -0.0015 46", &s), TEXTCMD_OK);
    CHECK_EQ(s.unix_ms, 1796470238000LL);
    CHECK_EQ(s.lat_e7, 514779000);
    CHECK_EQ(s.lon_e7, -15000);
    CHECK_EQ(s.alt_dm, 460);

    /* lower case, extra spaces and tabs, explicit plus, negative altitude */
    CHECK_EQ(parse("  set\t1796470238000   +48.8584  2.2945   -12.34 ", &s),
             TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, 488584000);
    CHECK_EQ(s.lon_e7, 22945000);
    CHECK_EQ(s.alt_dm, -123);

    /* extremes */
    CHECK_EQ(parse("SET 1000000000000 -90 180 10000", &s), TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, -900000000);
    CHECK_EQ(s.lon_e7, 1800000000);
    CHECK_EQ(s.alt_dm, 100000);
    CHECK_EQ(parse("SET 9999999999999 90.0000000 -180.0 -500", &s),
             TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, 900000000);
    CHECK_EQ(s.lon_e7, -1800000000);
    CHECK_EQ(s.alt_dm, -5000);
}

static void rounding(void)
{
    textcmd_set_t s = { 0 };
    /* 8th decimal rounds half away from zero; later digits are ignored */
    CHECK_EQ(parse("SET 1796470238000 1.00000004 -1.00000005 0.04", &s),
             TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, 10000000);
    CHECK_EQ(s.lon_e7, -10000001);
    CHECK_EQ(s.alt_dm, 0);
    CHECK_EQ(parse("SET 1796470238000 1.000000049999 0 0.05", &s),
             TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, 10000000);
    CHECK_EQ(s.alt_dm, 1);
    /* fewer decimals than the scale */
    CHECK_EQ(parse("SET 1796470238000 0.5 -0.5 0.5", &s), TEXTCMD_OK);
    CHECK_EQ(s.lat_e7, 5000000);
    CHECK_EQ(s.lon_e7, -5000000);
    CHECK_EQ(s.alt_dm, 5);
}

static void rejects(void)
{
    textcmd_set_t s = { 111, 222, 333, 444 };
    CHECK_EQ(parse("", &s), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(parse("   ", &s), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(parse("GET", &s), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(parse("SETX 1 2 3 4", &s), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(parse("SET", &s), TEXTCMD_ERR_USAGE);
    CHECK_EQ(parse("SET 1796470238000 51.4779 -0.0015", &s),
             TEXTCMD_ERR_USAGE);
    CHECK_EQ(parse("SET 1796470238000 51.4779 -0.0015 46 extra", &s),
             TEXTCMD_ERR_USAGE);

    /* time: seconds instead of milliseconds, junk, sign, too long */
    CHECK_EQ(parse("SET 1796470238 51.4779 -0.0015 46", &s),
             TEXTCMD_ERR_TIME);
    CHECK_EQ(parse("SET 17964702380x0 51.4779 -0.0015 46", &s),
             TEXTCMD_ERR_TIME);
    CHECK_EQ(parse("SET -1796470238000 51.4779 -0.0015 46", &s),
             TEXTCMD_ERR_TIME);
    CHECK_EQ(parse("SET 1796470238000.5 51.4779 -0.0015 46", &s),
             TEXTCMD_ERR_TIME);
    CHECK_EQ(parse("SET 99999999999999999999 51.4779 -0.0015 46", &s),
             TEXTCMD_ERR_TIME);

    /* latitude */
    CHECK_EQ(parse("SET 1796470238000 90.0000001 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 -91 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 5e1 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 .5 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 51. 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 51,4779 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 nan 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 1.2.3 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 - 0 0", &s), TEXTCMD_ERR_LAT);
    CHECK_EQ(parse("SET 1796470238000 1234567 0 0", &s), TEXTCMD_ERR_LAT);

    /* longitude and altitude */
    CHECK_EQ(parse("SET 1796470238000 0 180.0000001 0", &s), TEXTCMD_ERR_LON);
    CHECK_EQ(parse("SET 1796470238000 0 -181 0", &s), TEXTCMD_ERR_LON);
    CHECK_EQ(parse("SET 1796470238000 0 east 0", &s), TEXTCMD_ERR_LON);
    CHECK_EQ(parse("SET 1796470238000 0 0 10000.1", &s), TEXTCMD_ERR_ALT);
    CHECK_EQ(parse("SET 1796470238000 0 0 -500.1", &s), TEXTCMD_ERR_ALT);
    CHECK_EQ(parse("SET 1796470238000 0 0 46m", &s), TEXTCMD_ERR_ALT);

    /* nothing was written on any failure */
    CHECK_EQ(s.unix_ms, 111);
    CHECK_EQ(s.lat_e7, 222);
    CHECK_EQ(s.lon_e7, 333);
    CHECK_EQ(s.alt_dm, 444);

    for (int e = TEXTCMD_OK; e <= TEXTCMD_ERR_ARGS + 1; e++) {
        CHECK(textcmd_err_text((textcmd_err_t)e) != NULL);
        CHECK(strlen(textcmd_err_text((textcmd_err_t)e)) < 48);
    }
}

static void other_commands(void)
{
    textcmd_t c = { .kind = TEXTCMD_STATUS, .feed_on = true };
    CHECK_EQ(textcmd_parse("FEED off", &c), TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_FEED);
    CHECK(!c.feed_on);
    CHECK_EQ(textcmd_parse(" feed  ON ", &c), TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_FEED);
    CHECK(c.feed_on);
    CHECK_EQ(textcmd_parse("STATUS", &c), TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_STATUS);
    CHECK_EQ(textcmd_parse("status\t", &c), TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_STATUS);
    CHECK_EQ(textcmd_parse("Clear", &c), TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_CLEAR);
    CHECK_EQ(textcmd_parse("SET 1796470238000 51.4779 -0.0015 46", &c),
             TEXTCMD_OK);
    CHECK_EQ(c.kind, TEXTCMD_SET);
    CHECK_EQ(c.set.lat_e7, 514779000);
    CHECK_EQ(c.set.alt_dm, 460);

    /* failures leave *out alone */
    textcmd_t k = { .kind = TEXTCMD_CLEAR, .feed_on = true };
    CHECK_EQ(textcmd_parse("FEED", &k), TEXTCMD_ERR_FEED);
    CHECK_EQ(textcmd_parse("FEED maybe", &k), TEXTCMD_ERR_FEED);
    CHECK_EQ(textcmd_parse("FEED on off", &k), TEXTCMD_ERR_FEED);
    CHECK_EQ(textcmd_parse("FEED 1", &k), TEXTCMD_ERR_FEED);
    CHECK_EQ(textcmd_parse("STATUS now", &k), TEXTCMD_ERR_ARGS);
    CHECK_EQ(textcmd_parse("CLEAR all", &k), TEXTCMD_ERR_ARGS);
    CHECK_EQ(textcmd_parse("STAT", &k), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(textcmd_parse("STATUSES", &k), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(textcmd_parse("", &k), TEXTCMD_ERR_UNKNOWN);
    CHECK_EQ(textcmd_parse("SET 1 2 3 4", &k), TEXTCMD_ERR_TIME);
    CHECK_EQ(textcmd_parse("SET 1 2 3", &k), TEXTCMD_ERR_USAGE);
    CHECK_EQ(k.kind, TEXTCMD_CLEAR);
    CHECK(k.feed_on);
}

/* Feed a string; count results and keep the last ready line. */
static int feed(textcmd_line_t *l, const char *s, char *last, int *too_long)
{
    int ready = 0;
    for (; *s; s++) {
        textcmd_line_result_t r = textcmd_line_feed(l, (uint8_t)*s);
        if (r == TEXTCMD_LINE_READY) {
            ready++;
            strcpy(last, l->buf);
        } else if (r == TEXTCMD_LINE_TOO_LONG) {
            (*too_long)++;
        }
    }
    return ready;
}

static void lines(void)
{
    textcmd_line_t l;
    char last[TEXTCMD_LINE_MAX + 1] = "";
    int too_long = 0;
    textcmd_line_init(&l);

    /* split across writes, ended by LF */
    CHECK_EQ(feed(&l, "SET 17964702", last, &too_long), 0);
    CHECK_EQ(feed(&l, "38000 51.4779 -0.0015 46\n", last, &too_long), 1);
    CHECK(strcmp(last, "SET 1796470238000 51.4779 -0.0015 46") == 0);

    /* CR LF gives one line, not a line and a blank; blank lines skipped */
    CHECK_EQ(feed(&l, "abc\r\n\r\n\n", last, &too_long), 1);
    CHECK(strcmp(last, "abc") == 0);

    /* two commands in one write; CR alone ends a line */
    CHECK_EQ(feed(&l, "one\rtwo\n", last, &too_long), 2);
    CHECK(strcmp(last, "two") == 0);
    CHECK_EQ(too_long, 0);

    /* exactly the maximum length is taken */
    char big[TEXTCMD_LINE_MAX + 8];
    memset(big, 'x', TEXTCMD_LINE_MAX);
    big[TEXTCMD_LINE_MAX] = '\n';
    big[TEXTCMD_LINE_MAX + 1] = '\0';
    CHECK_EQ(feed(&l, big, last, &too_long), 1);
    CHECK_EQ(strlen(last), TEXTCMD_LINE_MAX);
    CHECK_EQ(too_long, 0);

    /* one byte more is reported once, and the next line is clean */
    memset(big, 'y', TEXTCMD_LINE_MAX + 1);
    big[TEXTCMD_LINE_MAX + 1] = '\0';
    CHECK_EQ(feed(&l, big, last, &too_long), 0);
    CHECK_EQ(feed(&l, "yyyy still the long one\r\nok\n", last, &too_long), 1);
    CHECK_EQ(too_long, 1);
    CHECK(strcmp(last, "ok") == 0);

    /* binary junk does not break the next line */
    const uint8_t junk[] = { 0xC0, 0x00, 0xFF, 0x7E, '\n' };
    for (size_t i = 0; i < sizeof junk; i++) {
        textcmd_line_feed(&l, junk[i]);
    }
    CHECK_EQ(feed(&l, "SET 1796470238000 0 0 0\n", last, &too_long), 1);
    textcmd_set_t s;
    CHECK_EQ(textcmd_parse_set(last, &s), TEXTCMD_OK);
}

int main(void)
{
    RUN(set_ok);
    RUN(rounding);
    RUN(rejects);
    RUN(other_commands);
    RUN(lines);
    T_DONE("textcmd");
}
