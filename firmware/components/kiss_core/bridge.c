/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "bridge.h"

#include <string.h>

#include "chunker.h"

/* F4HWN KISS app default: 40 flags = 267 ms; KISS TXDELAY is in 10 ms. */
#define DEFAULT_TXDELAY_MS 270

static uint32_t now(const bridge_t *b)
{
    return b->ops.now_ms ? b->ops.now_ms(b->ops.ctx) : 0;
}

static bool reached(uint32_t t_now, uint32_t deadline)
{
    return (int32_t)(t_now - deadline) >= 0;
}

static void touch(bridge_t *b)
{
    atomic_store(&b->last_activity_ms, now(b));
}

void bridge_init(bridge_t *b, const bridge_ops_t *ops, const bridge_cfg_t *cfg)
{
    memset(b, 0, sizeof *b);
    b->ops = *ops;
    if (cfg != NULL) {
        b->cfg = *cfg;
    } else {
        b->cfg.pace_tx = true;
        b->cfg.tx_margin_ms = 400;
    }
    ring_init(&b->to_ble, b->to_ble_mem, sizeof b->to_ble_mem);
    ring_init(&b->to_usb, b->to_usb_mem, sizeof b->to_usb_mem);
    atomic_store(&b->txq_head, 0);
    atomic_store(&b->txq_tail, 0);
    /* Phone side: a frame may legitimately start without a FEND only on a
     * brand-new connection; be strict and wait for the first FEND. */
    kiss_decoder_init(&b->ble_dec, b->ble_dec_mem, sizeof b->ble_dec_mem,
                      false);
    /* Radio side: the F4HWN app always starts frames with FEND, but a link
     * opened mid-frame should not lose the first frame's tail silently;
     * counting only, so strict is fine too. */
    kiss_decoder_init(&b->usb_dec, b->usb_dec_mem, sizeof b->usb_dec_mem,
                      false);
    atomic_store(&b->mtu, BLE_ATT_MTU_MIN);
    b->txdelay_ms = DEFAULT_TXDELAY_MS;
    touch(b);
}

uint32_t bridge_airtime_ms(size_t wire_len, uint16_t txdelay_ms)
{
    /* wire_len includes 2 FENDs + command byte; escapes inflate it, which
     * only makes the estimate conservative. AX.25 adds a 2-byte FCS, bit
     * stuffing up to 1/5 extra (budget 20%), and 3 tail flags. */
    size_t payload = wire_len > 3 ? wire_len - 3 : 0;
    uint32_t bits = (uint32_t)((payload + 2) * 8);
    bits += bits / 5;
    bits += 3 * 8;
    return txdelay_ms + (bits * 1000u + 1199u) / 1200u;
}

/* ---- radio -> phone ---------------------------------------------------- */

static void count_radio_frame(void *ctx, const uint8_t *frame, size_t len)
{
    (void)frame;
    (void)len;
    bridge_t *b = ctx;
    b->stats.frames_from_radio++;
}

void bridge_on_usb_rx(bridge_t *b, const uint8_t *data, size_t len)
{
    b->stats.bytes_from_radio += (uint32_t)len;
    kiss_decoder_feed(&b->usb_dec, data, len, count_radio_frame, b);
    if (atomic_load(&b->ble_subscribed)) {
        ring_write(&b->to_ble, data, len); /* shortfall counted as dropped */
    } else {
        b->stats.bytes_discarded += (uint32_t)len;
    }
    touch(b);
}

/* ---- phone -> radio ---------------------------------------------------- */

static unsigned txq_count(const bridge_t *b)
{
    return atomic_load(&((bridge_t *)b)->txq_head) -
           atomic_load(&((bridge_t *)b)->txq_tail);
}

unsigned bridge_tx_pending(const bridge_t *b)
{
    return txq_count(b);
}

static void queue_phone_frame(void *ctx, const uint8_t *frame, size_t len)
{
    bridge_t *b = ctx;
    uint8_t wire[BRIDGE_FRAME_WIRE_MAX];

    b->stats.frames_from_phone++;
    size_t n = kiss_encode(frame, len, wire, sizeof wire);
    if (n == 0 || txq_count(b) >= BRIDGE_TX_FRAMES ||
        !ring_write_all(&b->to_usb, wire, n)) {
        b->stats.frames_dropped_full++;
        return;
    }
    unsigned head = atomic_load(&b->txq_head);
    b->txq_len[head % BRIDGE_TX_FRAMES] = (uint16_t)n;
    atomic_store(&b->txq_head, head + 1); /* publish after the bytes */
}

void bridge_on_ble_write(bridge_t *b, const uint8_t *data, size_t len)
{
    uint32_t before = b->ble_dec.overflows + b->ble_dec.bad_escapes;
    kiss_decoder_feed(&b->ble_dec, data, len, queue_phone_frame, b);
    b->stats.phone_bad_frames +=
        (b->ble_dec.overflows + b->ble_dec.bad_escapes) - before;
    touch(b);
}

/* ---- link state -------------------------------------------------------- */

void bridge_set_usb_open(bridge_t *b, bool open)
{
    if (open) {
        /* New enumeration: the radio restarts its framing too. */
        kiss_decoder_reset(&b->usb_dec);
    }
    atomic_store(&b->usb_open, open);
    touch(b);
}

void bridge_set_ble_connected(bridge_t *b, bool connected)
{
    atomic_store(&b->ble_connected, connected);
    if (!connected) {
        atomic_store(&b->ble_subscribed, false);
        atomic_store(&b->mtu, BLE_ATT_MTU_MIN);
        /* A half-written frame from the old phone must not prefix the
         * next connection's first frame. Called from the BLE host task,
         * which owns ble_dec. */
        kiss_decoder_reset(&b->ble_dec);
    }
    touch(b);
}

void bridge_set_ble_subscribed(bridge_t *b, bool subscribed)
{
    atomic_store(&b->ble_subscribed, subscribed);
    touch(b);
}

void bridge_set_mtu(bridge_t *b, uint16_t mtu)
{
    atomic_store(&b->mtu, mtu);
}

/* ---- consumer ---------------------------------------------------------- */

static bool pump_to_phone(bridge_t *b)
{
    if (!atomic_load(&b->ble_subscribed)) {
        size_t n = ring_purge(&b->to_ble);
        b->stats.bytes_discarded += (uint32_t)n;
        return n > 0;
    }
    uint8_t chunk[BLE_CHUNK_MAX];
    size_t max = chunk_size_for_mtu((uint16_t)atomic_load(&b->mtu));
    size_t n = ring_peek(&b->to_ble, chunk, max);
    if (n == 0) {
        return false;
    }
    if (b->ops.ble_notify(b->ops.ctx, chunk, n) != 0) {
        b->stats.notify_busy++;
        return false; /* keep the bytes; retry next poll */
    }
    ring_skip(&b->to_ble, n);
    b->stats.bytes_to_phone += (uint32_t)n;
    return true;
}

static void pop_frame(bridge_t *b, uint16_t len)
{
    ring_skip(&b->to_usb, len);
    atomic_store(&b->txq_tail, atomic_load(&b->txq_tail) + 1);
    b->usb_tx_failures = 0;
}

static bool pump_to_radio(bridge_t *b)
{
    if (txq_count(b) == 0 || !atomic_load(&b->usb_open)) {
        return false; /* frames wait while the USB link recovers */
    }
    uint32_t t = now(b);
    if (!reached(t, b->next_tx_ms)) {
        return false;
    }

    unsigned tail = atomic_load(&b->txq_tail);
    uint16_t len = b->txq_len[tail % BRIDGE_TX_FRAMES];
    uint8_t wire[BRIDGE_FRAME_WIRE_MAX];
    size_t got = ring_peek(&b->to_usb, wire, len);
    if (got != len) {
        /* Cannot happen with a single producer; resync defensively. */
        ring_purge(&b->to_usb);
        atomic_store(&b->txq_tail, atomic_load(&b->txq_head));
        return false;
    }

    if (b->ops.usb_tx(b->ops.ctx, wire, len) != 0) {
        b->stats.usb_tx_errors++;
        if (++b->usb_tx_failures >= BRIDGE_USB_TX_RETRIES) {
            b->stats.frames_dropped_usb++;
            pop_frame(b, len);
        }
        return false;
    }

    /* wire = FEND cmd ... FEND; cmd may itself be escaped, never FEND. */
    uint8_t cmd = wire[1] == KISS_FESC ? KISS_FEND : wire[1];
    uint8_t nib = cmd == KISS_CMD_RETURN ? KISS_CMD_RETURN : (cmd & 0x0F);
    if (nib == KISS_CMD_TXDELAY && len >= 4) {
        b->txdelay_ms = (uint16_t)(wire[2] * 10u);
    }
    if (nib == KISS_CMD_DATA && b->cfg.pace_tx) {
        b->next_tx_ms = t + bridge_airtime_ms(len, b->txdelay_ms) +
                        b->cfg.tx_margin_ms;
    }
    b->stats.frames_to_radio++;
    pop_frame(b, len);
    return true;
}

bool bridge_poll(bridge_t *b)
{
    bool did = pump_to_phone(b);
    did |= pump_to_radio(b);
    return did;
}
