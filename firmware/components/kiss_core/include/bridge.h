/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * bridge — the byte pump between the radio (USB CDC) and the phone (BLE),
 * kept free of ESP-IDF so it runs under the host tests.
 *
 *   radio --USB rx--> to_ble ring --(MTU-3 chunks)--> RX notify --> phone
 *   phone --TX write--> KISS decoder --> whole re-encoded frames
 *                        --> to_usb ring + frame-length FIFO --> USB tx --> radio
 *
 * Radio -> phone is passed through byte for byte (the phone reassembles); a
 * KISS decoder on that side only counts frames.
 *
 * While no phone is subscribed, the same bytes are cut into whole KISS frames
 * and kept in a backlog (newest wins when it fills; optional age limit).
 * When a phone subscribes, the backlog is replayed in order, then the live
 * stream resumes on a frame boundary. Only the bridge task touches it.
 *
 * Phone -> radio is reassembled into complete frames first, because the
 * F4HWN KISS app handles one host frame at a time: a frame that arrives while
 * another waits for the channel is dropped. So whole frames go to the radio,
 * one per USB write, optionally spaced by an air-time estimate (`pace_tx`).
 *
 * Threading (SPSC everywhere):
 *   bridge_on_ble_write      — BLE host task (producer of to_usb)
 *   bridge_on_usb_rx         — USB CDC driver task (producer of to_ble)
 *   bridge_poll              — bridge task (consumer of both)
 *   bridge_set_* / flags     — any task (atomics)
 */
#ifndef BRIDGE_H
#define BRIDGE_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss.h"
#include "ring_buf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BRIDGE_TO_BLE_CAP    4096 /* radio -> phone, raw KISS bytes       */
#define BRIDGE_TO_USB_CAP    2048 /* phone -> radio, encoded frames       */
#define BRIDGE_TX_FRAMES     8    /* frames queued toward the radio       */
#define BRIDGE_USB_TX_RETRIES 3   /* failed USB writes before a frame drops */
#define BRIDGE_BACKLOG_CAP   8192 /* frames kept for an absent phone      */
#define BRIDGE_BACKLOG_HDR   6    /* per frame: length (2) + time (4)     */
#define BRIDGE_AUX_MAX       128  /* largest frame aux_frame may return   */
/* Wire size of the largest frame we forward (command byte + 329 bytes). */
#define BRIDGE_FRAME_WIRE_MAX KISS_ENCODED_MAX(KISS_MAX_FRAME)

typedef struct {
    /* Write one complete encoded frame to the radio. 0 on success. */
    int (*usb_tx)(void *ctx, const uint8_t *data, size_t len);
    /* Send one RX notification. 0 on success, <0 = try again later. */
    int (*ble_notify)(void *ctx, const uint8_t *data, size_t len);
    uint32_t (*now_ms)(void *ctx);
    void *ctx;
    /* Optional. Asked by the bridge task whenever the USB link is free:
     * write one complete KISS frame of the bridge's own (FEND..FEND) into
     * `out` and return its length, or 0 for nothing to send. Used to feed
     * the radio time and position. Because the bridge task is the only USB
     * writer and writes whole frames, such a frame can never land inside
     * one the phone is sending. */
    size_t (*aux_frame)(void *ctx, uint8_t *out, size_t cap);
} bridge_ops_t;

typedef struct {
    bool pace_tx;            /* space data frames by estimated air time  */
    uint16_t tx_margin_ms;   /* added to each estimate (channel access)  */
    bool backlog;            /* keep frames while no phone is subscribed */
    uint32_t backlog_max_age_ms; /* drop older frames; 0 = no age limit  */
} bridge_cfg_t;

typedef struct {
    uint32_t frames_from_radio;   /* complete KISS frames seen from USB    */
    uint32_t bytes_from_radio;
    uint32_t bytes_to_phone;      /* notified                              */
    uint32_t bytes_discarded;     /* radio bytes with nobody subscribed and
                                     the backlog off                       */
    uint32_t backlog_stored;      /* frames put in the backlog             */
    uint32_t backlog_replayed;    /* frames sent to a phone from it        */
    uint32_t backlog_evicted;     /* pushed out by newer frames (full)     */
    uint32_t backlog_expired;     /* older than the age limit              */
    uint32_t notify_busy;         /* notify refused (mbufs), retried       */
    uint32_t frames_from_phone;   /* complete frames reassembled from BLE  */
    uint32_t frames_to_radio;
    uint32_t frames_dropped_full; /* queue toward radio full               */
    uint32_t frames_dropped_usb;  /* USB writes failed BRIDGE_USB_TX_RETRIES */
    uint32_t usb_tx_errors;
    uint32_t aux_frames_to_radio; /* the bridge's own frames (time, position) */
    uint32_t phone_bad_frames;    /* overflow / bad escape from the phone  */
} bridge_stats_t;

typedef struct {
    bridge_ops_t ops;
    bridge_cfg_t cfg;

    ring_buf_t to_ble;
    ring_buf_t to_usb;
    uint8_t to_ble_mem[BRIDGE_TO_BLE_CAP];
    uint8_t to_usb_mem[BRIDGE_TO_USB_CAP];

    /* Frame-length FIFO paired with to_usb (same producer/consumer). */
    uint16_t txq_len[BRIDGE_TX_FRAMES];
    atomic_uint txq_head;
    atomic_uint txq_tail;

    kiss_decoder_t ble_dec;               /* BLE host task only     */
    uint8_t ble_dec_mem[KISS_MAX_FRAME];
    kiss_decoder_t usb_dec;               /* USB driver task only   */
    uint8_t usb_dec_mem[KISS_MAX_FRAME];

    atomic_bool usb_open;
    atomic_bool ble_connected;
    atomic_bool ble_subscribed;
    atomic_uint mtu;
    atomic_uint last_activity_ms;
    atomic_bool bl_resync;                /* radio re-enumerated: drop the
                                             half frame the backlog holds   */

    /* bridge task only */
    kiss_decoder_t bl_dec;                /* cuts the idle stream in frames */
    uint8_t bl_dec_mem[KISS_MAX_FRAME];
    uint8_t bl_mem[BRIDGE_BACKLOG_CAP];   /* circular: [len:2][t:4][wire]   */
    uint16_t bl_head, bl_used;            /* oldest record; bytes in use    */
    uint16_t bl_frames;
    uint16_t bl_replay_off;               /* bytes of the head frame sent   */
    bool bl_live;                         /* live bytes went to a phone     */
    uint32_t next_tx_ms;
    uint8_t usb_tx_failures;
    uint16_t txdelay_ms;                  /* tracked from KISS TXDELAY */

    bridge_stats_t stats;                 /* written by the owning tasks */
} bridge_t;

void bridge_init(bridge_t *b, const bridge_ops_t *ops, const bridge_cfg_t *cfg);

/* Producers. */
void bridge_on_usb_rx(bridge_t *b, const uint8_t *data, size_t len);
void bridge_on_ble_write(bridge_t *b, const uint8_t *data, size_t len);

/* Link state. */
void bridge_set_usb_open(bridge_t *b, bool open);
void bridge_set_ble_connected(bridge_t *b, bool connected);
void bridge_set_ble_subscribed(bridge_t *b, bool subscribed);
void bridge_set_mtu(bridge_t *b, uint16_t mtu);

/* Consumer: move what can move now. Returns true if anything moved. */
bool bridge_poll(bridge_t *b);

/* Frames held for a phone that is not connected yet. */
unsigned bridge_backlog_frames(const bridge_t *b);

/* Frames waiting for the radio. */
unsigned bridge_tx_pending(const bridge_t *b);

/* Estimated on-air duration of a KISS data frame of `wire_len` bytes
 * (FEND..FEND, escaped) at 1200 bd AFSK, including TXDELAY and tail. */
uint32_t bridge_airtime_ms(size_t wire_len, uint16_t txdelay_ms);

#ifdef __cplusplus
}
#endif

#endif /* BRIDGE_H */
