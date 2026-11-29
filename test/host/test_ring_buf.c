/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <pthread.h>

#include "ring_buf.h"
#include "t.h"

static void init_rejects_bad_caps(void)
{
    ring_buf_t rb;
    uint8_t m[8];
    CHECK(!ring_init(&rb, m, 0));
    CHECK(!ring_init(&rb, m, 6));
    CHECK(!ring_init(&rb, NULL, 8));
    CHECK(ring_init(&rb, m, 8));
    CHECK_EQ(ring_free(&rb), 8);
}

static void write_read_wrap(void)
{
    ring_buf_t rb;
    uint8_t m[8], out[8];
    ring_init(&rb, m, sizeof m);
    for (int round = 0; round < 50; round++) {
        uint8_t in[5] = { (uint8_t)round, 1, 2, 3, 4 };
        CHECK_EQ(ring_write(&rb, in, 5), 5);
        CHECK_EQ(ring_used(&rb), 5);
        CHECK_EQ(ring_read(&rb, out, sizeof out), 5);
        CHECK_MEM(in, out, 5);
    }
    CHECK_EQ(ring_dropped(&rb), 0);
}

static void full_drops_and_counts(void)
{
    ring_buf_t rb;
    uint8_t m[8], in[12] = { 0 }, out[16];
    ring_init(&rb, m, sizeof m);
    CHECK_EQ(ring_write(&rb, in, 12), 8);
    CHECK_EQ(ring_dropped(&rb), 4);
    CHECK_EQ(ring_free(&rb), 0);
    CHECK_EQ(ring_write(&rb, in, 1), 0);
    CHECK_EQ(ring_dropped(&rb), 5);
    CHECK_EQ(ring_read(&rb, out, sizeof out), 8);
}

static void write_all_is_atomic(void)
{
    ring_buf_t rb;
    uint8_t m[8], in[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    ring_init(&rb, m, sizeof m);
    CHECK(ring_write_all(&rb, in, 5));
    CHECK(!ring_write_all(&rb, in, 4));
    CHECK_EQ(ring_used(&rb), 5);
    CHECK_EQ(ring_dropped(&rb), 4);
    CHECK(ring_write_all(&rb, in, 3));
}

static void peek_skip_purge(void)
{
    ring_buf_t rb;
    uint8_t m[16], in[6] = { 1, 2, 3, 4, 5, 6 }, out[6];
    ring_init(&rb, m, sizeof m);
    ring_write(&rb, in, 6);
    CHECK_EQ(ring_peek(&rb, out, 4), 4);
    CHECK_EQ(ring_used(&rb), 6);
    CHECK_EQ(ring_skip(&rb, 2), 2);
    CHECK_EQ(ring_peek(&rb, out, 6), 4);
    CHECK_EQ(out[0], 3);
    CHECK_EQ(ring_skip(&rb, 99), 4);
    ring_write(&rb, in, 6);
    CHECK_EQ(ring_purge(&rb), 6);
    CHECK_EQ(ring_used(&rb), 0);
}

/* SPSC under real concurrency: a counting byte stream must arrive intact. */
#define N_BYTES 2000000
static ring_buf_t g_rb;

static void *producer(void *arg)
{
    (void)arg;
    uint32_t v = 0;
    while (v < N_BYTES) {
        uint8_t buf[37];
        size_t n = 0;
        while (n < sizeof buf && v + n < N_BYTES) {
            buf[n] = (uint8_t)((v + n) * 31u);
            n++;
        }
        size_t off = 0;
        while (off < n) {
            size_t space = ring_free(&g_rb);
            size_t w = n - off < space ? n - off : space;
            off += ring_write(&g_rb, buf + off, w);
        }
        v += (uint32_t)n;
    }
    return NULL;
}

static void spsc_threads(void)
{
    static uint8_t m[256];
    ring_init(&g_rb, m, sizeof m);
    pthread_t th;
    pthread_create(&th, NULL, producer, NULL);
    uint32_t v = 0;
    int bad = 0;
    while (v < N_BYTES) {
        uint8_t buf[53];
        size_t n = ring_read(&g_rb, buf, sizeof buf);
        for (size_t i = 0; i < n; i++, v++) {
            bad += buf[i] != (uint8_t)(v * 31u);
        }
    }
    pthread_join(th, NULL);
    CHECK_EQ(bad, 0);
    CHECK_EQ(ring_dropped(&g_rb), 0);
    CHECK_EQ(ring_used(&g_rb), 0);
}

int main(void)
{
    RUN(init_rejects_bad_caps);
    RUN(write_read_wrap);
    RUN(full_drops_and_counts);
    RUN(write_all_is_atomic);
    RUN(peek_skip_purge);
    RUN(spsc_threads);
    T_DONE("test_ring_buf");
}
