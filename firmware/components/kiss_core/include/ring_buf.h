/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Lock-free single-producer / single-consumer byte ring. Capacity must be a
 * power of two. head/tail are free-running counters (wrap via mask), so
 * used = head - tail works across size_t overflow.
 *
 * One producer task may call ring_write/ring_free; one consumer task may call
 * ring_read/ring_peek/ring_skip/ring_used. ring_purge is a consumer call.
 */
#ifndef RING_BUF_H
#define RING_BUF_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t mask;
    atomic_size_t head;    /* producer-owned */
    atomic_size_t tail;    /* consumer-owned */
    atomic_uint dropped;   /* bytes refused by ring_write (full) */
} ring_buf_t;

bool ring_init(ring_buf_t *rb, uint8_t *storage, size_t cap);

/* Copies as much as fits; returns bytes written. Shortfall counts as
 * dropped. */
size_t ring_write(ring_buf_t *rb, const uint8_t *data, size_t len);
/* All-or-nothing write: returns false (and counts the bytes as dropped) when
 * `len` does not fit. Used for whole KISS frames. */
bool ring_write_all(ring_buf_t *rb, const uint8_t *data, size_t len);

size_t ring_read(ring_buf_t *rb, uint8_t *out, size_t max);
/* Copy without consuming; pair with ring_skip once the bytes are delivered. */
size_t ring_peek(const ring_buf_t *rb, uint8_t *out, size_t max);
size_t ring_skip(ring_buf_t *rb, size_t n);
size_t ring_purge(ring_buf_t *rb);

size_t ring_used(const ring_buf_t *rb);
size_t ring_free(const ring_buf_t *rb);
uint32_t ring_dropped(const ring_buf_t *rb);

#ifdef __cplusplus
}
#endif

#endif /* RING_BUF_H */
