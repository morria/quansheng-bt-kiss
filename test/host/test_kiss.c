/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "kiss.h"
#include "t.h"

typedef struct {
    uint8_t frames[8][KISS_MAX_FRAME];
    size_t lens[8];
    int n;
} sink_t;

static void on_frame(void *ctx, const uint8_t *f, size_t len)
{
    sink_t *s = ctx;
    if (s->n < 8) {
        memcpy(s->frames[s->n], f, len);
        s->lens[s->n] = len;
    }
    s->n++;
}

static uint8_t mem[KISS_MAX_FRAME];

static void encode_plain(void)
{
    const uint8_t f[] = { 0x00, 'A', 'B' };
    uint8_t out[16];
    size_t n = kiss_encode(f, sizeof f, out, sizeof out);
    const uint8_t want[] = { 0xC0, 0x00, 'A', 'B', 0xC0 };
    CHECK_EQ(n, sizeof want);
    CHECK_MEM(out, want, sizeof want);
}

static void encode_escapes(void)
{
    const uint8_t f[] = { 0x00, 0xC0, 0xDB, 0xDC, 0xDD };
    uint8_t out[16];
    size_t n = kiss_encode(f, sizeof f, out, sizeof out);
    const uint8_t want[] = { 0xC0, 0x00, 0xDB, 0xDC, 0xDB, 0xDD,
                             0xDC, 0xDD, 0xC0 };
    CHECK_EQ(n, sizeof want);
    CHECK_MEM(out, want, sizeof want);
}

static void encode_too_small(void)
{
    const uint8_t f[] = { 0x00, 0xC0, 0x01 };
    uint8_t out[8];
    /* needs FEND 00 DB DC 01 FEND = 6 */
    CHECK_EQ(kiss_encode(f, sizeof f, out, 5), 0);
    CHECK_EQ(kiss_encode(f, sizeof f, out, 6), 6);
    CHECK_EQ(kiss_encode(f, sizeof f, out, 1), 0);
    CHECK_EQ(kiss_encode(f, 0, out, 2), 2);
}

static void encode_data_matches_encode(void)
{
    uint8_t ax[40], f[41], a[100], b[100];
    for (size_t i = 0; i < sizeof ax; i++) {
        ax[i] = (uint8_t)(0xB8 + i); /* crosses C0 and DB */
    }
    f[0] = 0x10; /* port 1, data */
    memcpy(f + 1, ax, sizeof ax);
    size_t na = kiss_encode(f, sizeof f, a, sizeof a);
    size_t nb = kiss_encode_data(1, ax, sizeof ax, b, sizeof b);
    CHECK(na > 0);
    CHECK_EQ(na, nb);
    CHECK_MEM(a, b, na);
    CHECK_EQ(kiss_encode_data(1, ax, sizeof ax, b, na - 1), 0);
}

static void worst_case_is_660(void)
{
    /* The BLE-KISS spec's figure: 329 bytes all escaped + 2 FENDs = 660. */
    uint8_t f[329], out[KISS_ENCODED_MAX(329)];
    memset(f, 0xC0, sizeof f);
    CHECK_EQ(sizeof out, 660);
    CHECK_EQ(kiss_encode(f, sizeof f, out, sizeof out), 660);
}

static void decode_roundtrip_all_bytes(void)
{
    uint8_t f[257], wire[600];
    f[0] = 0;
    for (int i = 0; i < 256; i++) {
        f[i + 1] = (uint8_t)i;
    }
    size_t n = kiss_encode(f, sizeof f, wire, sizeof wire);
    CHECK(n > 0);
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, n, on_frame, &s);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.lens[0], sizeof f);
    CHECK_MEM(s.frames[0], f, sizeof f);
}

static void decode_byte_at_a_time(void)
{
    const uint8_t wire[] = { 0xC0, 0x00, 0xDB, 0xDC, 0x41, 0xDB, 0xDD, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    for (size_t i = 0; i < sizeof wire; i++) {
        kiss_decoder_feed(&d, &wire[i], 1, on_frame, &s);
    }
    const uint8_t want[] = { 0x00, 0xC0, 0x41, 0xDB };
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.lens[0], sizeof want);
    CHECK_MEM(s.frames[0], want, sizeof want);
}

static void decode_back_to_back_and_empty(void)
{
    /* Shared FEND between frames, plus runs of FENDs (empty frames). */
    const uint8_t wire[] = { 0xC0, 0xC0, 0x00, 1, 0xC0, 0x00, 2, 0xC0,
                             0xC0, 0xC0, 0x00, 3, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 3);
    CHECK_EQ(s.frames[0][1], 1);
    CHECK_EQ(s.frames[1][1], 2);
    CHECK_EQ(s.frames[2][1], 3);
    CHECK_EQ(d.frames, 3);
}

static void decode_leading_garbage(void)
{
    const uint8_t wire[] = { 0x55, 0xAA, 0x00, 0xC0, 0x00, 9, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.lens[0], 2);

    /* assume_open: the unterminated head counts as a frame. */
    sink_t s2 = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, true);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s2);
    CHECK_EQ(s2.n, 2);
    CHECK_EQ(s2.lens[0], 3);
}

static void decode_bad_escape_drops_frame(void)
{
    const uint8_t wire[] = { 0xC0, 0x00, 0xDB, 0x41, 0x42, 0xC0,
                             0x00, 7, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.frames[0][1], 7);
    CHECK_EQ(d.bad_escapes, 1);
}

static void decode_fesc_then_fend(void)
{
    /* A frame cut right after FESC, then a clean one. */
    const uint8_t wire[] = { 0xC0, 0x00, 0x41, 0xDB, 0xC0, 0x00, 8, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.frames[0][1], 8);
    CHECK_EQ(d.bad_escapes, 1);
}

static void decode_overflow_then_recovers(void)
{
    uint8_t small[4];
    const uint8_t wire[] = { 0xC0, 0, 1, 2, 3, 4, 5, 0xC0, 0, 1, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, small, sizeof small, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 1);
    CHECK_EQ(s.lens[0], 2);
    CHECK_EQ(d.overflows, 1);
}

static void decode_truncated_frame_restart(void)
{
    /* The radio ends a frame it could not finish by starting the next with
     * FEND: the cut frame is delivered as a (short) frame, by design of
     * KISS; what matters is that the next one is whole. */
    const uint8_t wire[] = { 0xC0, 0x00, 1, 2, 3, /* cut */
                             0xC0, 0x00, 4, 5, 0xC0 };
    kiss_decoder_t d;
    sink_t s = { 0 };
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, wire, sizeof wire, on_frame, &s);
    CHECK_EQ(s.n, 2);
    CHECK_EQ(s.lens[1], 3);
    CHECK_EQ(s.frames[1][1], 4);
}

static void cmd_and_port(void)
{
    const uint8_t a[] = { 0x21 }, b[] = { 0xFF }, c[] = { 0x00 };
    CHECK_EQ(kiss_cmd(a), KISS_CMD_TXDELAY);
    CHECK_EQ(kiss_port(a), 2);
    CHECK_EQ(kiss_cmd(b), KISS_CMD_RETURN);
    CHECK_EQ(kiss_cmd(c), KISS_CMD_DATA);
}

int main(void)
{
    RUN(encode_plain);
    RUN(encode_escapes);
    RUN(encode_too_small);
    RUN(encode_data_matches_encode);
    RUN(worst_case_is_660);
    RUN(decode_roundtrip_all_bytes);
    RUN(decode_byte_at_a_time);
    RUN(decode_back_to_back_and_empty);
    RUN(decode_leading_garbage);
    RUN(decode_bad_escape_drops_frame);
    RUN(decode_fesc_then_fend);
    RUN(decode_overflow_then_recovers);
    RUN(decode_truncated_frame_restart);
    RUN(cmd_and_port);
    T_DONE("test_kiss");
}
