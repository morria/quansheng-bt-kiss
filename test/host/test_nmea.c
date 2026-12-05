/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "nmea_build.h"
#include "t.h"

static void utc_known_dates(void)
{
    nmea_utc_t t;
    nmea_utc_from_unix(0, &t);
    CHECK(t.year == 1970 && t.month == 1 && t.day == 1 && t.hour == 0);
    nmea_utc_from_unix(1796470238, &t);          /* 2026-12-05 11:30:38 UTC */
    CHECK_EQ(t.year, 2026); CHECK_EQ(t.month, 12); CHECK_EQ(t.day, 5);
    CHECK_EQ(t.hour, 11); CHECK_EQ(t.min, 30); CHECK_EQ(t.sec, 38);
    nmea_utc_from_unix(1835481599, &t);          /* 2028-02-29 23:59:59 */
    CHECK_EQ(t.year, 2028); CHECK_EQ(t.month, 2); CHECK_EQ(t.day, 29);
    CHECK_EQ(t.hour, 23); CHECK_EQ(t.sec, 59);
    nmea_utc_from_unix(1835481600, &t);          /* one second later */
    CHECK_EQ(t.month, 3); CHECK_EQ(t.day, 1); CHECK_EQ(t.hour, 0);
}

static void year_rollover(void)
{
    nmea_utc_t t;
    nmea_pos_t p = { 514779000, -15000, 460 };
    char s[NMEA_MAX + 1];
    nmea_utc_from_unix(1798761599, &t);          /* 2026-12-31 23:59:59 */
    nmea_rmc(s, sizeof s, &t, &p);
    CHECK(strstr(s, ",311226,") != NULL);
    CHECK(strncmp(s, "$GPRMC,235959,", 14) == 0);
    nmea_utc_from_unix(1798761600, &t);
    nmea_rmc(s, sizeof s, &t, &p);
    CHECK(strstr(s, ",010127,") != NULL);
    CHECK(strncmp(s, "$GPRMC,000000,", 14) == 0);
}

static void checksum_reference(void)
{
    /* the textbook GGA example */
    const char *body = "GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,"
                       "M,46.9,M,,";
    CHECK_EQ(nmea_checksum(body, strlen(body)), 0x47);
}

static void golden_sentences(void)
{
    /* expected strings computed independently (Python) */
    nmea_utc_t t = { 2026, 12, 5, 11, 30, 38 };
    /* Royal Observatory, Greenwich: north, and just west of the meridian */
    nmea_pos_t home = { 514779000, -15000, 460 };
    char s[NMEA_MAX + 1];
    size_t n = nmea_rmc(s, sizeof s, &t, &home);
    CHECK(strcmp(s, "$GPRMC,113038,A,5128.6740,N,00000.0900,W,0.0,0.0,"
                    "051226,,,A*6A") == 0);
    CHECK_EQ(n, strlen(s));
    n = nmea_gga(s, sizeof s, &t, &home);
    CHECK(strcmp(s, "$GPGGA,113038,5128.6740,N,00000.0900,W,1,08,1.0,46.0,"
                    "M,0.0,M,,*51") == 0);
    CHECK_EQ(n, strlen(s));

    nmea_utc_t ny = { 2026, 12, 31, 23, 59, 59 };
    nmea_pos_t sydney = { -338688000, 1512093000, 0 };    /* S and E */
    nmea_rmc(s, sizeof s, &ny, &sydney);
    CHECK(strcmp(s, "$GPRMC,235959,A,3352.1280,S,15112.5580,E,0.0,0.0,"
                    "311226,,,A*6B") == 0);

    nmea_utc_t zero = { 2030, 1, 1, 0, 0, 0 };
    nmea_pos_t null_island = { 0, 0, -123 };              /* below sea level */
    nmea_gga(s, sizeof s, &zero, &null_island);
    CHECK(strcmp(s, "$GPGGA,000000,0000.0000,N,00000.0000,E,1,08,1.0,-12.3,"
                    "M,0.0,M,,*66") == 0);
}

static void limits(void)
{
    nmea_utc_t t = { 2026, 1, 2, 3, 4, 5 };
    char s[NMEA_MAX + 1];
    nmea_pos_t far = { 900000000, -1800000000, 88488 };   /* pole, dateline */
    size_t n = nmea_gga(s, sizeof s, &t, &far);
    CHECK(n > 0 && n <= NMEA_MAX);
    CHECK(strstr(s, ",9000.0000,N,18000.0000,W,") != NULL);
    CHECK(strstr(s, ",8848.8,M,") != NULL);
    /* minutes that round up to 60 carry into the degrees */
    nmea_pos_t edge = { 409999999, 0, 0 };
    nmea_rmc(s, sizeof s, &t, &edge);
    CHECK(strstr(s, ",4100.0000,N,") != NULL);
    nmea_pos_t bad = { 900000001, 0, 0 };
    CHECK_EQ(nmea_rmc(s, sizeof s, &t, &bad), 0);
    bad.lat_e7 = 0;
    bad.lon_e7 = -1800000001;
    CHECK_EQ(nmea_gga(s, sizeof s, &t, &bad), 0);
    CHECK_EQ(nmea_rmc(s, 20, &t, &far), 0);               /* too small */
    /* every sentence carries a checksum that matches its own body */
    n = nmea_rmc(s, sizeof s, &t, &far);
    CHECK(n > 3 && s[n - 3] == '*');
    char want[3];
    snprintf(want, sizeof want, "%02X", nmea_checksum(s + 1, n - 4));
    CHECK(strcmp(s + n - 2, want) == 0);
}

static void maidenhead(void)
{
    int32_t lat, lon;
    CHECK(maidenhead_to_pos("IO91xl", &lat, &lon));       /* Greenwich */
    CHECK(lat > 514790000 && lat < 514793000);            /* centre: 51.4792 N */
    CHECK(lon > -418000 && lon < -415000);                /* 0.0417 W */
    CHECK(maidenhead_to_pos("io91XL", &lat, &lon));
    CHECK(lat > 514790000 && lat < 514793000);
    CHECK(maidenhead_to_pos("IO91", &lat, &lon));
    CHECK_EQ(lat, 515000000);                             /* centre of the square */
    CHECK_EQ(lon, -10000000);
    CHECK(maidenhead_to_pos("JO62qm51", &lat, &lon));
    CHECK(lat > 525000000 && lat < 525500000);
    CHECK(!maidenhead_to_pos("IO9", &lat, &lon));
    CHECK(!maidenhead_to_pos("ZZ00", &lat, &lon));
    CHECK(!maidenhead_to_pos("IO91zz", &lat, &lon));
    CHECK(!maidenhead_to_pos("IOxxxl", &lat, &lon));

    char g[7];
    maidenhead_from_pos(514779000, -15000, g);
    CHECK(strcmp(g, "IO91xl") == 0);
    maidenhead_from_pos(-338688000, 1512093000, g);
    CHECK(strcmp(g, "QF56od") == 0);
    maidenhead_from_pos(900000000, 1800000000, g);        /* clamped */
    CHECK(strcmp(g, "RR99xx") == 0);
}

int main(void)
{
    RUN(utc_known_dates);
    RUN(year_rollover);
    RUN(checksum_reference);
    RUN(golden_sentences);
    RUN(limits);
    RUN(maidenhead);
    T_DONE("test_nmea");
}
