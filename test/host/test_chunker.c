/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "chunker.h"
#include "kiss.h"
#include "t.h"

static void sizes(void)
{
    CHECK_EQ(chunk_size_for_mtu(23), 20);
    CHECK_EQ(chunk_size_for_mtu(0), 20);   /* below the legal minimum */
    CHECK_EQ(chunk_size_for_mtu(185), 182); /* typical iOS */
    CHECK_EQ(chunk_size_for_mtu(247), 244);
    CHECK_EQ(chunk_size_for_mtu(517), 244); /* clamped to our buffer */
}

static void counts(void)
{
    CHECK_EQ(chunk_count(0, 20), 0);
    CHECK_EQ(chunk_count(1, 20), 1);
    CHECK_EQ(chunk_count(20, 20), 1);
    CHECK_EQ(chunk_count(21, 20), 2);
    CHECK_EQ(chunk_count(660, 20), 33);
    CHECK_EQ(chunk_count(660, 182), 4);
    CHECK_EQ(chunk_count(10, 0), 0);
    CHECK_EQ(chunk_len_at(45, 20, 0), 20);
    CHECK_EQ(chunk_len_at(45, 20, 40), 5);
    CHECK_EQ(chunk_len_at(45, 20, 45), 0);
}

typedef struct {
    uint8_t f[KISS_MAX_FRAME];
    size_t len;
    int n;
} got_t;

static void on_frame(void *ctx, const uint8_t *f, size_t len)
{
    got_t *g = ctx;
    memcpy(g->f, f, len);
    g->len = len;
    g->n++;
}

/* Split a worst-case frame at every MTU and reassemble it. */
static void split_and_reassemble(void)
{
    uint8_t frame[KISS_MAX_FRAME], wire[KISS_ENCODED_MAX(KISS_MAX_FRAME)];
    for (size_t i = 0; i < sizeof frame; i++) {
        frame[i] = (i % 3 == 0) ? 0xC0 : (i % 3 == 1) ? 0xDB : (uint8_t)i;
    }
    frame[0] = 0x00;
    size_t n = kiss_encode(frame, sizeof frame, wire, sizeof wire);
    CHECK(n > 0);

    for (uint16_t mtu = 23; mtu <= 517; mtu++) {
        size_t chunk = chunk_size_for_mtu(mtu);
        uint8_t mem[KISS_MAX_FRAME];
        kiss_decoder_t d;
        got_t g = { .n = 0 };
        kiss_decoder_init(&d, mem, sizeof mem, false);
        size_t units = 0;
        for (size_t off = 0; off < n;) {
            size_t l = chunk_len_at(n, chunk, off);
            CHECK(l > 0 && l <= chunk && l <= (size_t)mtu - 3);
            kiss_decoder_feed(&d, wire + off, l, on_frame, &g);
            off += l;
            units++;
        }
        CHECK_EQ(units, chunk_count(n, chunk));
        CHECK_EQ(g.n, 1);
        CHECK_EQ(g.len, sizeof frame);
        CHECK_MEM(g.f, frame, sizeof frame);
    }
}

int main(void)
{
    RUN(sizes);
    RUN(counts);
    RUN(split_and_reassemble);
    T_DONE("test_chunker");
}
