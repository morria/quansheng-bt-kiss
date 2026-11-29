/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * KISS framing (Chepponis & Karn, 1987): FEND-delimited frames with
 * FESC/TFEND/TFESC transparency. Pure C, no ESP-IDF dependency, so it is
 * unit tested on the host (test/host).
 *
 * A "frame" here is the unescaped content between two FENDs: the command
 * byte (port << 4 | command) followed by the payload (an AX.25 frame without
 * FCS for a data frame).
 */
#ifndef KISS_H
#define KISS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KISS_FEND  0xC0
#define KISS_FESC  0xDB
#define KISS_TFEND 0xDC
#define KISS_TFESC 0xDD

/* Command nibble (low 4 bits of the first byte). */
#define KISS_CMD_DATA        0x00
#define KISS_CMD_TXDELAY     0x01
#define KISS_CMD_P           0x02
#define KISS_CMD_SLOTTIME    0x03
#define KISS_CMD_TXTAIL      0x04
#define KISS_CMD_FULLDUPLEX  0x05
#define KISS_CMD_SETHARDWARE 0x06
#define KISS_CMD_RETURN      0xFF /* whole byte, not a nibble */

/* AX.25 limit the BLE-KISS spec quotes: 329 bytes; plus the command byte. */
#define KISS_MAX_FRAME 330
/* Worst case on the wire: every byte escaped, plus two FENDs. The BLE-KISS
 * API asks for at least 2 * 329 + 2 = 660 bytes of buffer each way. */
#define KISS_ENCODED_MAX(n) (2 * (n) + 2)

typedef void (*kiss_frame_cb)(void *ctx, const uint8_t *frame, size_t len);

typedef struct {
    uint8_t *buf;      /* caller storage for one unescaped frame            */
    size_t cap;
    size_t len;
    bool in_frame;     /* a FEND has been seen (or `assume_open` at start)  */
    bool escaped;      /* previous byte was FESC                            */
    bool discard;      /* overflow / bad escape: drop until the next FEND   */
    uint32_t frames;   /* complete frames delivered                         */
    uint32_t overflows;
    uint32_t bad_escapes;
} kiss_decoder_t;

/* `assume_open`: treat the stream as already inside a frame, so a first
 * frame without a leading FEND still parses (the F4HWN app does the same).
 * Leave false for links where a mid-frame start is likely garbage. */
void kiss_decoder_init(kiss_decoder_t *d, uint8_t *storage, size_t cap,
                       bool assume_open);
void kiss_decoder_reset(kiss_decoder_t *d);

/* Feed bytes; `cb` runs once per complete, non-empty, well-formed frame.
 * Back-to-back FENDs (empty frames) are ignored, as the spec allows. */
void kiss_decoder_feed(kiss_decoder_t *d, const uint8_t *data, size_t len,
                       kiss_frame_cb cb, void *ctx);

/* Escape `frame` (command byte included) between two FENDs into `out`.
 * Returns bytes written, or 0 if `out_cap` is too small (nothing useful is
 * left in `out` then). */
size_t kiss_encode(const uint8_t *frame, size_t len, uint8_t *out,
                   size_t out_cap);

/* Build a KISS data frame for `port` from an AX.25 payload. Same return. */
size_t kiss_encode_data(uint8_t port, const uint8_t *ax25, size_t len,
                        uint8_t *out, size_t out_cap);

static inline uint8_t kiss_cmd(const uint8_t *frame)
{
    return frame[0] == KISS_CMD_RETURN ? KISS_CMD_RETURN : (frame[0] & 0x0F);
}

static inline uint8_t kiss_port(const uint8_t *frame)
{
    return (uint8_t)(frame[0] >> 4);
}

#ifdef __cplusplus
}
#endif

#endif /* KISS_H */
