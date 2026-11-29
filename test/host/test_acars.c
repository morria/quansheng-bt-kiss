/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "acars.h"
#include "t.h"

static acars_msg_t got[8];
static int n_got;

static void on_msg(void *ctx, const acars_msg_t *m)
{
    (void)ctx;
    if (n_got < 8) {
        got[n_got] = *m;
    }
    n_got++;
}

/* SOH + block, as the radio writes it. */
static size_t wire(uint8_t *out, const char *mode_addr_ack_label_bi,
                   const char *text, uint8_t end)
{
    size_t n = 0;
    out[n++] = ACARS_SOH;
    memcpy(out + n, mode_addr_ack_label_bi, 12);
    n += 12;
    if (text != NULL) {
        out[n++] = ACARS_STX;
        memcpy(out + n, text, strlen(text));
        n += strlen(text);
    }
    out[n++] = end;
    return n;
}

static void reset(acars_parser_t *p)
{
    acars_parser_init(p);
    n_got = 0;
    memset(got, 0, sizeof got);
}

static void downlink(void)
{
    acars_parser_t p;
    uint8_t w[300];
    reset(&p);
    /* mode 2, N12345, NAK, label H1, block 3 */
    size_t n = wire(w, "2.N12345\x15H13", "M01AUA0123#M1BPOS\r\nN40.7W073.9 ",
                    ACARS_ETX);
    acars_parser_feed(&p, w, n, on_msg, NULL);
    CHECK_EQ(n_got, 1);
    CHECK_EQ(got[0].mode, '2');
    CHECK(strcmp(got[0].reg, "N12345") == 0);
    CHECK_EQ(got[0].ack, '!');
    CHECK(strcmp(got[0].label, "H1") == 0);
    CHECK_EQ(got[0].block_id, '3');
    CHECK(got[0].down);
    CHECK(!got[0].more);
    CHECK(strcmp(got[0].msn, "M01A") == 0);
    CHECK(strcmp(got[0].flight, "UA0123") == 0);
    CHECK(strcmp(got[0].text, "#M1BPOS\nN40.7W073.9") == 0);
    CHECK_EQ(got[0].text_len, strlen(got[0].text));
}

static void uplink_keeps_all_text(void)
{
    acars_parser_t p;
    uint8_t w[300];
    reset(&p);
    size_t n = wire(w, "2.N54321A_\x7f" "B", "GATE B22 ON ARRIVAL", ACARS_ETB);
    acars_parser_feed(&p, w, n, on_msg, NULL);
    CHECK_EQ(n_got, 1);
    CHECK(!got[0].down);
    CHECK(got[0].more);
    CHECK(strcmp(got[0].label, "_d") == 0);
    CHECK_EQ(got[0].ack, 'A');
    CHECK(strcmp(got[0].msn, "") == 0);
    CHECK(strcmp(got[0].flight, "") == 0);
    CHECK(strcmp(got[0].text, "GATE B22 ON ARRIVAL") == 0);
}

static void no_text_and_short_downlink(void)
{
    acars_parser_t p;
    uint8_t w[300];
    reset(&p);
    size_t n = wire(w, "2.G-ABCD\x15Q05", NULL, ACARS_ETX);
    n += wire(w + n, "2.G-ABCD\x15Q06", "S12A", ACARS_ETX); /* too short for msn+flight */
    acars_parser_feed(&p, w, n, on_msg, NULL);
    CHECK_EQ(n_got, 2);
    CHECK(strcmp(got[0].reg, "G-ABCD") == 0);
    CHECK_EQ(got[0].text_len, 0);
    CHECK(strcmp(got[1].text, "S12A") == 0);
    CHECK(strcmp(got[1].flight, "") == 0);
}

static void split_feeds_and_noise(void)
{
    acars_parser_t p;
    uint8_t w[400];
    reset(&p);
    size_t n = 0;
    const uint8_t kiss[] = { 0xC0, 0x00, 0x82, 0xA0, 0x03, 0xF0, 0x21, 0xC0 };
    memcpy(w, kiss, sizeof kiss);          /* KISS traffic is ignored */
    n += sizeof kiss;
    n += wire(w + n, "2.N11111\x15" "5Z1", "M02ADL0042HELLO", ACARS_ETX);
    w[n++] = 0x55;
    n += wire(w + n, "2.N22222\x15" "5Z2", "M03ADL0043WORLD", ACARS_ETX);
    for (size_t i = 0; i < n; i++) {
        acars_parser_feed(&p, w + i, 1, on_msg, NULL);
    }
    CHECK_EQ(n_got, 2);
    CHECK(strcmp(got[0].text, "HELLO") == 0);
    CHECK(strcmp(got[1].text, "WORLD") == 0);
    CHECK_EQ(p.blocks, 2);
}

static void rejects_bad_blocks(void)
{
    acars_parser_t p;
    uint8_t w[600];
    reset(&p);
    /* 8-bit byte inside */
    size_t n = wire(w, "2.N11111\x15H11", "M01AUA0001AB", ACARS_ETX);
    w[20] |= 0x80;
    acars_parser_feed(&p, w, n, on_msg, NULL);
    /* text without STX */
    n = wire(w, "2.N11111\x15H11", NULL, ACARS_ETX);
    w[n - 1] = 'X';
    w[n++] = 'Y';
    w[n++] = ACARS_ETX;
    acars_parser_feed(&p, w, n, on_msg, NULL);
    /* never ends */
    w[0] = ACARS_SOH;
    memset(w + 1, 'A', 400);
    acars_parser_feed(&p, w, 401, on_msg, NULL);
    /* cut short by the next SOH, which is then accepted */
    n = wire(w, "2.N11111\x15H11", "M01AUA0001CUT", ACARS_ETX) - 4;
    n += wire(w + n, "2.N33333\x15H12", "M01AUA0002OK", ACARS_ETX);
    acars_parser_feed(&p, w, n, on_msg, NULL);
    CHECK_EQ(n_got, 1);
    CHECK(strcmp(got[0].reg, "N33333") == 0);
    CHECK_EQ(p.rejected, 4);
}

static void longest_block(void)
{
    acars_parser_t p;
    uint8_t w[300];
    char text[ACARS_TEXT_MAX + 1];
    reset(&p);
    memset(text, 'x', ACARS_TEXT_MAX);
    memcpy(text, "M01AUA0001", 10);
    text[ACARS_TEXT_MAX] = '\0';
    size_t n = wire(w, "2.N11111\x15H11", text, ACARS_ETX);
    CHECK_EQ(n, 1 + ACARS_BLOCK_MAX);
    acars_parser_feed(&p, w, n, on_msg, NULL);
    CHECK_EQ(n_got, 1);
    CHECK_EQ(got[0].text_len, ACARS_TEXT_MAX - 10);
}

static void store_wraps_and_walks(void)
{
    static acars_store_t s;
    acars_msg_t m = { 0 };
    acars_store_init(&s);
    CHECK(acars_store_next(&s, 0) == NULL);
    for (uint32_t i = 1; i <= 5; i++) {
        m.text[0] = (char)('a' + i);
        CHECK_EQ(acars_store_add(&s, &m, i * 100), i);
    }
    const acars_msg_t *x = acars_store_next(&s, 0);
    CHECK(x != NULL && x->seq == 1 && x->t_ms == 100);
    x = acars_store_next(&s, 3);
    CHECK(x != NULL && x->seq == 4);
    CHECK(acars_store_next(&s, 5) == NULL);
    CHECK(acars_store_next(&s, 99) == NULL);

    for (uint32_t i = 6; i <= ACARS_STORE_CAP + 10; i++) {
        acars_store_add(&s, &m, i);
    }
    CHECK_EQ(acars_store_last_seq(&s), ACARS_STORE_CAP + 10);
    x = acars_store_next(&s, 0);       /* oldest still held */
    CHECK(x != NULL && x->seq == 11);
    uint32_t count = 0, after = 0;
    while ((x = acars_store_next(&s, after)) != NULL) {
        CHECK(x->seq > after);
        after = x->seq;
        count++;
    }
    CHECK_EQ(count, ACARS_STORE_CAP);
}

static void json_and_line(void)
{
    acars_msg_t m = { 0 };
    char out[ACARS_JSON_MAX];
    m.seq = 7;
    m.t_ms = 123456;
    m.mode = '2';
    strcpy(m.reg, "N12345");
    m.ack = '!';
    strcpy(m.label, "H1");
    m.block_id = '3';
    m.down = true;
    strcpy(m.msn, "M01A");
    strcpy(m.flight, "UA0123");
    strcpy(m.text, "A \"B\" \\C\nD");
    m.text_len = (uint8_t)strlen(m.text);
    size_t n = acars_json(&m, out, sizeof out);
    out[n] = '\0';
    const char *want =
        "{\"seq\":7,\"t\":123456,\"mode\":\"2\",\"reg\":\"N12345\","
        "\"ack\":\"!\",\"label\":\"H1\",\"blk\":\"3\",\"dir\":\"down\","
        "\"more\":false,\"msn\":\"M01A\",\"flight\":\"UA0123\","
        "\"text\":\"A \\\"B\\\" \\\\C\\nD\"}";
    CHECK(strcmp(out, want) == 0);
    CHECK_EQ(acars_json(&m, out, 40), 0);       /* does not fit */

    n = acars_line(&m, out, sizeof out);
    out[n] = '\0';
    CHECK(strcmp(out, "N12345 UA0123 H1 3v A \"B\" \\C | D\r\n") == 0);
    n = acars_line(&m, out, 12);                /* truncated, still ends */
    CHECK_EQ(n, 12);
    CHECK(out[10] == '\r' && out[11] == '\n');

    /* worst case fits the documented bound */
    memset(m.text, '"', ACARS_TEXT_MAX);
    m.text[ACARS_TEXT_MAX] = '\0';
    char big[ACARS_JSON_MAX];
    CHECK(acars_json(&m, big, sizeof big) > 0);
}

int main(void)
{
    RUN(downlink);
    RUN(uplink_keeps_all_text);
    RUN(no_text_and_short_downlink);
    RUN(split_feeds_and_noise);
    RUN(rejects_bad_blocks);
    RUN(longest_block);
    RUN(store_wraps_and_walks);
    RUN(json_and_line);
    T_DONE("test_acars");
}
