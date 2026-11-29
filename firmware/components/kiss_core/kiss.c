/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "kiss.h"

void kiss_decoder_init(kiss_decoder_t *d, uint8_t *storage, size_t cap,
                       bool assume_open)
{
    d->buf = storage;
    d->cap = cap;
    d->frames = 0;
    d->overflows = 0;
    d->bad_escapes = 0;
    kiss_decoder_reset(d);
    d->in_frame = assume_open;
}

void kiss_decoder_reset(kiss_decoder_t *d)
{
    d->len = 0;
    d->in_frame = false;
    d->escaped = false;
    d->discard = false;
}

static void put(kiss_decoder_t *d, uint8_t b)
{
    if (d->discard) {
        return;
    }
    if (d->len >= d->cap) {
        d->discard = true;
        d->overflows++;
        return;
    }
    d->buf[d->len++] = b;
}

void kiss_decoder_feed(kiss_decoder_t *d, const uint8_t *data, size_t len,
                       kiss_frame_cb cb, void *ctx)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];

        if (b == KISS_FEND) {
            /* A FEND always ends (or starts) a frame, escaped or not: a
             * sender that cut a frame short restarts with FEND, and the
             * cut frame must be dropped, not glued to the next one. */
            if (d->in_frame && d->len > 0 && !d->discard && !d->escaped) {
                d->frames++;
                if (cb != NULL) {
                    cb(ctx, d->buf, d->len);
                }
            } else if (d->escaped && !d->discard) {
                d->bad_escapes++;
            }
            d->len = 0;
            d->escaped = false;
            d->discard = false;
            d->in_frame = true;
            continue;
        }

        if (!d->in_frame) {
            continue; /* noise before the first FEND */
        }

        if (d->escaped) {
            d->escaped = false;
            if (b == KISS_TFEND) {
                put(d, KISS_FEND);
            } else if (b == KISS_TFESC) {
                put(d, KISS_FESC);
            } else {
                /* Protocol violation: drop the whole frame rather than
                 * forward something the sender did not mean. */
                if (!d->discard) {
                    d->bad_escapes++;
                }
                d->discard = true;
            }
            continue;
        }

        if (b == KISS_FESC) {
            d->escaped = true;
            continue;
        }
        put(d, b);
    }
}

size_t kiss_encode(const uint8_t *frame, size_t len, uint8_t *out,
                   size_t out_cap)
{
    size_t k = 0;
    if (out_cap < 2) {
        return 0;
    }
    out[k++] = KISS_FEND;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = frame[i];
        if (b == KISS_FEND || b == KISS_FESC) {
            if (k + 2 > out_cap - 1) {
                return 0;
            }
            out[k++] = KISS_FESC;
            out[k++] = (b == KISS_FEND) ? KISS_TFEND : KISS_TFESC;
        } else {
            if (k + 1 > out_cap - 1) {
                return 0;
            }
            out[k++] = b;
        }
    }
    out[k++] = KISS_FEND;
    return k;
}

size_t kiss_encode_data(uint8_t port, const uint8_t *ax25, size_t len,
                        uint8_t *out, size_t out_cap)
{
    /* Encode the command byte and payload without a temporary copy. */
    uint8_t cmd = (uint8_t)((port & 0x0F) << 4 | KISS_CMD_DATA);
    size_t head = kiss_encode(&cmd, 1, out, out_cap);
    if (head == 0) {
        return 0;
    }
    /* head = FEND cmd [esc] FEND; re-encode the payload over the trailing
     * FEND. */
    size_t k = head - 1;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = ax25[i];
        size_t need = (b == KISS_FEND || b == KISS_FESC) ? 2 : 1;
        if (k + need + 1 > out_cap) {
            return 0;
        }
        if (need == 2) {
            out[k++] = KISS_FESC;
            out[k++] = (b == KISS_FEND) ? KISS_TFEND : KISS_TFESC;
        } else {
            out[k++] = b;
        }
    }
    out[k++] = KISS_FEND;
    return k;
}
