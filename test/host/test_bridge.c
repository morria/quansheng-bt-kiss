/* SPDX-License-Identifier: GPL-3.0-or-later
 * End-to-end simulation of the byte pump with mock USB/BLE/clock. */
#include "bridge.h"
#include "chunker.h"
#include "t.h"

typedef struct {
    uint32_t now;
    uint8_t usb[8192];
    size_t usb_len;
    size_t usb_writes[64];
    int n_usb_writes;
    int usb_fail;      /* fail this many usb_tx calls */
    uint8_t ble[8192];
    size_t ble_len;
    size_t ble_units[512];
    int n_ble_units;
    int ble_fail;
} world_t;

static world_t w;
static bridge_t b; /* large: static */

static int usb_tx(void *ctx, const uint8_t *d, size_t n)
{
    (void)ctx;
    if (w.usb_fail > 0) {
        w.usb_fail--;
        return -1;
    }
    memcpy(w.usb + w.usb_len, d, n);
    w.usb_len += n;
    w.usb_writes[w.n_usb_writes++] = n;
    return 0;
}

static int ble_notify(void *ctx, const uint8_t *d, size_t n)
{
    (void)ctx;
    if (w.ble_fail > 0) {
        w.ble_fail--;
        return -1;
    }
    memcpy(w.ble + w.ble_len, d, n);
    w.ble_len += n;
    w.ble_units[w.n_ble_units++] = n;
    return 0;
}

static uint32_t now_ms(void *ctx)
{
    (void)ctx;
    return w.now;
}

static void setup_cfg(bool pace, bool backlog, uint32_t max_age_ms)
{
    memset(&w, 0, sizeof w);
    w.now = 1000;
    const bridge_ops_t ops = { usb_tx, ble_notify, now_ms, NULL, NULL };
    const bridge_cfg_t cfg = { .pace_tx = pace, .tx_margin_ms = 400,
                               .backlog = backlog,
                               .backlog_max_age_ms = max_age_ms };
    bridge_init(&b, &ops, &cfg);
    bridge_set_usb_open(&b, true);
    bridge_set_ble_connected(&b, true);
    bridge_set_ble_subscribed(&b, true);
}

static void setup(bool pace)
{
    setup_cfg(pace, false, 0);
}

static void drain(void)
{
    for (int i = 0; i < 1000 && bridge_poll(&b); i++) {
    }
}

static size_t make_frame(uint8_t *wire, size_t cap, uint8_t tag, size_t len)
{
    uint8_t f[KISS_MAX_FRAME];
    f[0] = 0x00;
    for (size_t i = 1; i < len; i++) {
        f[i] = (uint8_t)(tag + i);
    }
    return kiss_encode(f, len, wire, cap);
}

static void radio_to_phone_chunks_at_mtu(void)
{
    setup(false);
    bridge_set_mtu(&b, 23);
    uint8_t wire[700];
    size_t n = make_frame(wire, sizeof wire, 0xB0, 100);
    /* The radio writes up to 64 bytes at a time. */
    for (size_t off = 0; off < n; off += 64) {
        bridge_on_usb_rx(&b, wire + off, n - off < 64 ? n - off : 64);
    }
    drain();
    CHECK_EQ(w.ble_len, n);
    CHECK_MEM(w.ble, wire, n);
    CHECK_EQ(w.n_ble_units, (int)chunk_count(n, 20));
    for (int i = 0; i < w.n_ble_units; i++) {
        CHECK(w.ble_units[i] <= 20);
    }
    CHECK_EQ(b.stats.frames_from_radio, 1);

    /* Larger MTU: fewer, larger units. */
    bridge_set_mtu(&b, 185);
    w.ble_len = 0;
    w.n_ble_units = 0;
    bridge_on_usb_rx(&b, wire, n);
    bridge_on_usb_rx(&b, wire, n);
    drain();
    CHECK_EQ(w.ble_len, 2 * n);
    CHECK_EQ(w.ble_units[0], 182);
}

static void radio_bytes_without_subscriber_are_discarded(void)
{
    setup(false);
    bridge_set_ble_subscribed(&b, false);
    uint8_t wire[64];
    size_t n = make_frame(wire, sizeof wire, 1, 20);
    bridge_on_usb_rx(&b, wire, n);
    drain();
    CHECK_EQ(w.ble_len, 0);
    CHECK_EQ(b.stats.bytes_discarded, n);
    /* A later subscriber does not get stale frames. */
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, 0);
}

static void notify_backpressure_keeps_bytes(void)
{
    setup(false);
    bridge_set_mtu(&b, 23);
    uint8_t wire[128];
    size_t n = make_frame(wire, sizeof wire, 3, 50);
    bridge_on_usb_rx(&b, wire, n);
    w.ble_fail = 3;
    CHECK(!bridge_poll(&b));
    CHECK(!bridge_poll(&b));
    CHECK(!bridge_poll(&b));
    drain();
    CHECK_EQ(w.ble_len, n);
    CHECK_MEM(w.ble, wire, n);
    CHECK_EQ(b.stats.notify_busy, 3);
}

static void phone_frame_split_across_writes_goes_out_whole(void)
{
    setup(false);
    uint8_t wire[700];
    size_t n = make_frame(wire, sizeof wire, 0xC0 - 5, 200); /* has escapes */
    for (size_t off = 0; off < n; off += 20) {
        bridge_on_ble_write(&b, wire + off, n - off < 20 ? n - off : 20);
        bridge_poll(&b);
        if (off + 20 < n) {
            CHECK_EQ(w.n_usb_writes, 0); /* nothing until the frame ends */
        }
    }
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    CHECK_EQ(w.usb_len, n);
    CHECK_MEM(w.usb, wire, n);
}

static void two_frames_in_one_write_are_two_usb_writes(void)
{
    setup(false);
    uint8_t wire[200];
    size_t a = make_frame(wire, sizeof wire, 1, 30);
    /* Second frame shares the first one's trailing FEND. */
    size_t c = make_frame(wire + a - 1, sizeof wire - a, 2, 40);
    bridge_on_ble_write(&b, wire, a - 1 + c);
    drain();
    CHECK_EQ(w.n_usb_writes, 2);
    CHECK_EQ(w.usb_writes[0], a);
    CHECK_EQ(w.usb_writes[1], c);
    CHECK_EQ(w.usb[0], 0xC0);
    CHECK_EQ(w.usb[a], 0xC0);
    CHECK_EQ(b.stats.frames_from_phone, 2);
}

static void data_frames_are_paced_by_airtime(void)
{
    setup(true);
    uint8_t wire[200];
    size_t n = make_frame(wire, sizeof wire, 1, 60);
    bridge_on_ble_write(&b, wire, n);
    bridge_on_ble_write(&b, wire, n);
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    CHECK_EQ(bridge_tx_pending(&b), 1);
    uint32_t wait = bridge_airtime_ms(n, 270) + 400;
    w.now += wait - 1;
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    w.now += 1;
    drain();
    CHECK_EQ(w.n_usb_writes, 2);
    /* 60-byte frame: (59+2)*8*1.2+24 bits ~ 0.5 s + 0.27 s TXDELAY. */
    CHECK(bridge_airtime_ms(n, 270) > 700 && bridge_airtime_ms(n, 270) < 900);
}

static void parameter_frames_are_not_paced_and_txdelay_tracked(void)
{
    setup(true);
    const uint8_t txdelay[] = { 0xC0, 0x01, 50, 0xC0 }; /* 500 ms */
    const uint8_t persist[] = { 0xC0, 0x02, 63, 0xC0 };
    uint8_t wire[100];
    size_t n = make_frame(wire, sizeof wire, 1, 20);
    bridge_on_ble_write(&b, txdelay, sizeof txdelay);
    bridge_on_ble_write(&b, persist, sizeof persist);
    bridge_on_ble_write(&b, wire, n);
    bridge_on_ble_write(&b, wire, n);
    drain();
    CHECK_EQ(w.n_usb_writes, 3); /* both params + first data frame */
    CHECK_EQ(b.txdelay_ms, 500);
    w.now += bridge_airtime_ms(n, 500) + 400;
    drain();
    CHECK_EQ(w.n_usb_writes, 4);
}

static void frames_wait_while_usb_is_down(void)
{
    setup(false);
    bridge_set_usb_open(&b, false); /* RF reset the radio's USB */
    uint8_t wire[100];
    size_t n = make_frame(wire, sizeof wire, 1, 20);
    bridge_on_ble_write(&b, wire, n);
    drain();
    CHECK_EQ(w.n_usb_writes, 0);
    CHECK_EQ(bridge_tx_pending(&b), 1);
    bridge_set_usb_open(&b, true);
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    CHECK_MEM(w.usb, wire, n);
}

static void usb_write_failure_retries_then_drops(void)
{
    setup(false);
    uint8_t wire[100];
    size_t n = make_frame(wire, sizeof wire, 1, 20);
    bridge_on_ble_write(&b, wire, n);
    w.usb_fail = 1;
    drain();
    drain();
    CHECK_EQ(w.n_usb_writes, 1); /* retried */
    bridge_on_ble_write(&b, wire, n);
    w.usb_fail = 100;
    for (int i = 0; i < 10; i++) {
        bridge_poll(&b);
    }
    CHECK_EQ(b.stats.frames_dropped_usb, 1);
    CHECK_EQ(bridge_tx_pending(&b), 0);
    CHECK_EQ(ring_used(&b.to_usb), 0);
}

static void queue_full_drops_whole_frames(void)
{
    setup(false);
    bridge_set_usb_open(&b, false);
    uint8_t wire[100];
    size_t n = make_frame(wire, sizeof wire, 1, 20);
    for (int i = 0; i < BRIDGE_TX_FRAMES + 3; i++) {
        bridge_on_ble_write(&b, wire, n);
    }
    CHECK_EQ(bridge_tx_pending(&b), BRIDGE_TX_FRAMES);
    CHECK_EQ(b.stats.frames_dropped_full, 3);
    bridge_set_usb_open(&b, true);
    drain();
    CHECK_EQ(w.n_usb_writes, BRIDGE_TX_FRAMES);
    for (int i = 0; i < w.n_usb_writes; i++) {
        CHECK_EQ(w.usb_writes[i], n);
    }
}

static void worst_case_frames_fit_both_ways(void)
{
    setup(false);
    bridge_set_mtu(&b, 247);
    uint8_t f[KISS_MAX_FRAME], wire[BRIDGE_FRAME_WIRE_MAX];
    memset(f, 0xC0, sizeof f);
    f[0] = 0;
    size_t n = kiss_encode(f, sizeof f, wire, sizeof wire);
    CHECK_EQ(n, 661); /* command byte + 329 escaped + 2 FENDs */
    bridge_on_ble_write(&b, wire, n);
    bridge_on_ble_write(&b, wire, n);
    bridge_on_usb_rx(&b, wire, n);
    drain();
    CHECK_EQ(w.usb_len, 2 * n);
    CHECK_MEM(w.usb, wire, n);
    CHECK_EQ(w.ble_len, n);
    CHECK_MEM(w.ble, wire, n);
    CHECK_EQ(b.stats.frames_dropped_full, 0);
}

static void garbage_from_phone_is_not_forwarded(void)
{
    setup(false);
    uint8_t big[1000];
    memset(big, 0x41, sizeof big);
    big[0] = 0xC0;
    bridge_on_ble_write(&b, big, sizeof big); /* oversize, no end */
    const uint8_t ok[] = { 0xC0, 0x00, 1, 2, 0xC0 };
    bridge_on_ble_write(&b, ok, sizeof ok);
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    CHECK_EQ(w.usb_len, sizeof ok);
    CHECK_EQ(b.stats.phone_bad_frames, 1);
}

static void disconnect_resets_partial_phone_frame(void)
{
    setup(false);
    const uint8_t half[] = { 0xC0, 0x00, 1, 2, 3 };
    bridge_on_ble_write(&b, half, sizeof half);
    bridge_set_ble_connected(&b, false);
    bridge_set_ble_connected(&b, true);
    const uint8_t ok[] = { 0xC0, 0x00, 9, 0xC0 };
    bridge_on_ble_write(&b, ok, sizeof ok);
    drain();
    CHECK_EQ(w.n_usb_writes, 1);
    CHECK_EQ(w.usb_len, sizeof ok);
    CHECK_MEM(w.usb, ok, sizeof ok);
}

/* ---- the bridge's own frames (time and position) -------------------------- */

static int aux_budget;      /* frames the mock source still has to offer */
static int aux_asked;

static size_t aux_frame(void *ctx, uint8_t *out, size_t cap)
{
    (void)ctx;
    aux_asked++;
    if (aux_budget <= 0) {
        return 0;
    }
    aux_budget--;
    const uint8_t f[] = { 0xC0, 0x06, 'N', '$', 'G', 'P', 0xC0 };
    if (cap < sizeof f) {
        return 0;
    }
    memcpy(out, f, sizeof f);
    return sizeof f;
}

static void setup_aux(bool pace)
{
    memset(&w, 0, sizeof w);
    w.now = 1000;
    const bridge_ops_t ops = { usb_tx, ble_notify, now_ms, NULL, aux_frame };
    const bridge_cfg_t cfg = { .pace_tx = pace, .tx_margin_ms = 400 };
    bridge_init(&b, &ops, &cfg);
    bridge_set_usb_open(&b, true);
    bridge_set_ble_connected(&b, true);
    bridge_set_ble_subscribed(&b, true);
    aux_budget = 0;
    aux_asked = 0;
}

/* Walk the bytes written to the radio: every write must be one whole frame,
 * so the stream is a clean sequence of FEND..FEND with nothing interleaved. */
static void check_usb_stream_is_whole_frames(void)
{
    size_t off = 0;
    for (int i = 0; i < w.n_usb_writes; i++) {
        size_t n = w.usb_writes[i];
        CHECK(n >= 2);
        CHECK_EQ(w.usb[off], 0xC0);
        CHECK_EQ(w.usb[off + n - 1], 0xC0);
        for (size_t k = 1; k + 1 < n; k++) {
            CHECK(w.usb[off + k] != 0xC0);
        }
        off += n;
    }
    CHECK_EQ(off, w.usb_len);
}

static void aux_frames_go_out_when_idle(void)
{
    setup_aux(false);
    aux_budget = 3;
    drain();
    CHECK_EQ(w.n_usb_writes, 3);
    CHECK_EQ(b.stats.aux_frames_to_radio, 3);
    check_usb_stream_is_whole_frames();
}

static void aux_never_lands_inside_a_phone_frame(void)
{
    setup_aux(false);
    uint8_t wire[700];
    size_t n = make_frame(wire, sizeof wire, 0x20, 200);
    aux_budget = 1000;                  /* always something to offer */
    /* the phone's frame arrives in 20-byte writes, with polls in between */
    for (size_t off = 0; off < n; off += 20) {
        bridge_on_ble_write(&b, wire + off, n - off < 20 ? n - off : 20);
        bridge_poll(&b);
        bridge_poll(&b);
    }
    for (int i = 0; i < 5; i++) {
        bridge_poll(&b);
    }
    check_usb_stream_is_whole_frames();
    /* the phone's frame is in there exactly once, unbroken */
    int found = 0;
    size_t off = 0;
    for (int i = 0; i < w.n_usb_writes; i++) {
        if (w.usb_writes[i] == n && memcmp(w.usb + off, wire, n) == 0) {
            found++;
        }
        off += w.usb_writes[i];
    }
    CHECK_EQ(found, 1);
    CHECK(b.stats.aux_frames_to_radio > 5);
}

static void aux_fills_the_pacing_gap_and_phone_frames_come_first(void)
{
    setup_aux(true);
    uint8_t wire[200];
    size_t n = make_frame(wire, sizeof wire, 1, 60);
    bridge_on_ble_write(&b, wire, n);
    bridge_on_ble_write(&b, wire, n);
    aux_budget = 2;
    drain();
    /* first data frame, then our two while the radio is busy with it */
    CHECK_EQ(w.n_usb_writes, 3);
    CHECK_EQ(w.usb_writes[0], n);
    CHECK_EQ(w.usb_writes[1], 7);
    CHECK_EQ(bridge_tx_pending(&b), 1);
    w.now += bridge_airtime_ms(n, 270) + 400;
    aux_budget = 5;
    bridge_poll(&b);                    /* the due phone frame wins */
    CHECK_EQ(w.usb_writes[3], n);
    check_usb_stream_is_whole_frames();
}

static void aux_waits_for_the_usb_link(void)
{
    setup_aux(false);
    bridge_set_usb_open(&b, false);
    aux_budget = 5;
    drain();
    CHECK_EQ(w.n_usb_writes, 0);
    CHECK_EQ(aux_asked, 0);             /* not even asked: nothing wasted */
    bridge_set_usb_open(&b, true);
    w.usb_fail = 1;                     /* one failed write is not retried */
    CHECK(!bridge_poll(&b));
    drain();
    CHECK_EQ(w.n_usb_writes, 4);
    CHECK_EQ(b.stats.usb_tx_errors, 1);
}

/* ---- backlog ------------------------------------------------------------ */

static void backlog_replays_in_order_then_goes_live(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    bridge_set_mtu(&b, 23);
    uint8_t f1[100], f2[100], f3[100], f4[100];
    size_t n1 = make_frame(f1, sizeof f1, 0x10, 30);
    size_t n2 = make_frame(f2, sizeof f2, 0xB0, 45);   /* has escapes */
    size_t n3 = make_frame(f3, sizeof f3, 0x30, 12);
    size_t n4 = make_frame(f4, sizeof f4, 0x40, 20);
    bridge_on_usb_rx(&b, f1, n1);
    drain();
    bridge_on_usb_rx(&b, f2, n2);
    bridge_on_usb_rx(&b, f3, n3);
    drain();
    CHECK_EQ(w.ble_len, 0);
    CHECK_EQ(bridge_backlog_frames(&b), 3);

    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, n1 + n2 + n3);
    CHECK_MEM(w.ble, f1, n1);
    CHECK_MEM(w.ble + n1, f2, n2);
    CHECK_MEM(w.ble + n1 + n2, f3, n3);
    for (int i = 0; i < w.n_ble_units; i++) {
        CHECK(w.ble_units[i] <= 20);
    }
    CHECK_EQ(bridge_backlog_frames(&b), 0);
    CHECK_EQ(b.stats.backlog_replayed, 3);

    bridge_on_usb_rx(&b, f4, n4);                       /* live again */
    drain();
    CHECK_EQ(w.ble_len, n1 + n2 + n3 + n4);
    CHECK_MEM(w.ble + n1 + n2 + n3, f4, n4);
}

static void backlog_drops_frames_past_the_age_limit(void)
{
    setup_cfg(false, true, 30u * 60u * 1000u);
    bridge_set_ble_subscribed(&b, false);
    uint8_t f1[64], f2[64];
    size_t n1 = make_frame(f1, sizeof f1, 1, 20);
    size_t n2 = make_frame(f2, sizeof f2, 2, 25);
    bridge_on_usb_rx(&b, f1, n1);
    drain();
    w.now += 20u * 60u * 1000u;
    bridge_on_usb_rx(&b, f2, n2);
    drain();
    w.now += 15u * 60u * 1000u;          /* f1 is 35 min old, f2 is 15 */
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, n2);
    CHECK_MEM(w.ble, f2, n2);
    CHECK_EQ(b.stats.backlog_expired, 1);
}

static void backlog_age_survives_clock_wrap(void)
{
    setup_cfg(false, true, 60000);
    w.now = 0xFFFFFF00u;                 /* about to wrap */
    bridge_set_ble_subscribed(&b, false);
    uint8_t f1[64];
    size_t n1 = make_frame(f1, sizeof f1, 1, 20);
    bridge_on_usb_rx(&b, f1, n1);
    drain();
    w.now += 1000;                       /* wrapped; frame is 1 s old */
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, n1);
}

static void backlog_full_keeps_the_newest(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    bridge_set_mtu(&b, 247);
    uint8_t f[300];
    size_t n = 0;
    const int total = 60;                /* 60 x ~208 B > 8192 */
    for (int i = 0; i < total; i++) {
        n = make_frame(f, sizeof f, (uint8_t)i, 200);
        f[2] = (uint8_t)(i + 1);         /* tag: first payload byte */
        bridge_on_usb_rx(&b, f, n);
        drain();
    }
    unsigned kept = bridge_backlog_frames(&b);
    CHECK(kept > 30 && kept < (unsigned)total);
    CHECK_EQ(b.stats.backlog_evicted, (unsigned)total - kept);
    bridge_set_ble_subscribed(&b, true);
    drain();
    /* what comes out is exactly the newest `kept` frames, in order */
    kiss_decoder_t d;
    uint8_t mem[KISS_MAX_FRAME];
    kiss_decoder_init(&d, mem, sizeof mem, false);
    kiss_decoder_feed(&d, w.ble, w.ble_len, NULL, NULL);
    CHECK_EQ(d.frames, kept);
    CHECK_EQ(w.ble[2], (uint8_t)(total - kept + 1));
    CHECK_EQ(w.ble[w.ble_len - n + 2], (uint8_t)total);
}

static void phone_connecting_mid_frame_gets_it_whole(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    uint8_t f1[100], f2[100];
    size_t n1 = make_frame(f1, sizeof f1, 1, 60);
    size_t n2 = make_frame(f2, sizeof f2, 2, 30);
    bridge_on_usb_rx(&b, f1, 25);        /* first part only */
    drain();
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, 0);              /* nothing half-sent */
    bridge_on_usb_rx(&b, f1 + 25, n1 - 25);
    bridge_on_usb_rx(&b, f2, n2);
    drain();
    CHECK_EQ(w.ble_len, n1 + n2);
    CHECK_MEM(w.ble, f1, n1);
    CHECK_MEM(w.ble + n1, f2, n2);
}

static void phone_leaving_mid_frame_does_not_store_the_tail(void)
{
    setup_cfg(false, true, 0);
    uint8_t f1[100], f2[100];
    size_t n1 = make_frame(f1, sizeof f1, 1, 60);
    size_t n2 = make_frame(f2, sizeof f2, 2, 30);
    bridge_on_usb_rx(&b, f1, 25);        /* live: phone takes the head */
    drain();
    CHECK_EQ(w.ble_len, 25);
    bridge_set_ble_subscribed(&b, false);
    bridge_on_usb_rx(&b, f1 + 25, n1 - 25);
    bridge_on_usb_rx(&b, f2, n2);
    drain();
    CHECK_EQ(bridge_backlog_frames(&b), 1);  /* only the whole one */
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, 25 + n2);
    CHECK_MEM(w.ble + 25, f2, n2);
}

static void replay_cut_short_starts_that_frame_again(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    bridge_set_mtu(&b, 23);
    uint8_t f1[100];
    size_t n1 = make_frame(f1, sizeof f1, 1, 70);
    bridge_on_usb_rx(&b, f1, n1);
    drain();
    bridge_set_ble_subscribed(&b, true);
    bridge_poll(&b);                     /* one 20-byte unit goes out */
    CHECK_EQ(w.ble_len, 20);
    bridge_set_ble_connected(&b, false); /* phone drops */
    drain();
    CHECK_EQ(bridge_backlog_frames(&b), 1);
    bridge_set_ble_connected(&b, true);
    bridge_set_ble_subscribed(&b, true);
    w.ble_len = 0;
    drain();
    CHECK_EQ(w.ble_len, n1);
    CHECK_MEM(w.ble, f1, n1);
}

static void backlog_ignores_non_kiss_bytes(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    /* an ACARS block from the radio's other app: no FEND anywhere */
    const uint8_t acars[] = "\x01" "2.N12345\x15H13\x02M01AUA0123HELLO\x03";
    bridge_on_usb_rx(&b, acars, sizeof acars - 1);
    drain();
    CHECK_EQ(bridge_backlog_frames(&b), 0);
}

static void radio_reset_drops_the_half_frame(void)
{
    setup_cfg(false, true, 0);
    bridge_set_ble_subscribed(&b, false);
    uint8_t f1[100], f2[100];
    size_t n1 = make_frame(f1, sizeof f1, 1, 60);
    size_t n2 = make_frame(f2, sizeof f2, 2, 30);
    bridge_on_usb_rx(&b, f1, n1 - 20);   /* cut by a USB reset */
    drain();
    bridge_set_usb_open(&b, false);
    bridge_set_usb_open(&b, true);
    bridge_on_usb_rx(&b, f2 + 1, n2 - 1);/* even without its leading FEND */
    bridge_on_usb_rx(&b, f2, n2);
    drain();
    CHECK_EQ(bridge_backlog_frames(&b), 1);
    bridge_set_ble_subscribed(&b, true);
    drain();
    CHECK_EQ(w.ble_len, n2);
    CHECK_MEM(w.ble, f2, n2);
}

int main(void)
{
    RUN(radio_to_phone_chunks_at_mtu);
    RUN(radio_bytes_without_subscriber_are_discarded);
    RUN(notify_backpressure_keeps_bytes);
    RUN(phone_frame_split_across_writes_goes_out_whole);
    RUN(two_frames_in_one_write_are_two_usb_writes);
    RUN(data_frames_are_paced_by_airtime);
    RUN(parameter_frames_are_not_paced_and_txdelay_tracked);
    RUN(frames_wait_while_usb_is_down);
    RUN(usb_write_failure_retries_then_drops);
    RUN(queue_full_drops_whole_frames);
    RUN(worst_case_frames_fit_both_ways);
    RUN(garbage_from_phone_is_not_forwarded);
    RUN(disconnect_resets_partial_phone_frame);
    RUN(aux_frames_go_out_when_idle);
    RUN(aux_never_lands_inside_a_phone_frame);
    RUN(aux_fills_the_pacing_gap_and_phone_frames_come_first);
    RUN(aux_waits_for_the_usb_link);
    RUN(backlog_replays_in_order_then_goes_live);
    RUN(backlog_drops_frames_past_the_age_limit);
    RUN(backlog_age_survives_clock_wrap);
    RUN(backlog_full_keeps_the_newest);
    RUN(phone_connecting_mid_frame_gets_it_whole);
    RUN(phone_leaving_mid_frame_does_not_store_the_tail);
    RUN(replay_cut_short_starts_that_frame_again);
    RUN(backlog_ignores_non_kiss_bytes);
    RUN(radio_reset_drops_the_half_frame);
    T_DONE("test_bridge");
}
