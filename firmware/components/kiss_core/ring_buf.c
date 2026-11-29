/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ring_buf.h"

bool ring_init(ring_buf_t *rb, uint8_t *storage, size_t cap)
{
    if (rb == NULL || storage == NULL || cap == 0 || (cap & (cap - 1)) != 0) {
        return false;
    }
    rb->buf = storage;
    rb->cap = cap;
    rb->mask = cap - 1;
    atomic_store_explicit(&rb->head, 0, memory_order_relaxed);
    atomic_store_explicit(&rb->tail, 0, memory_order_relaxed);
    atomic_store_explicit(&rb->dropped, 0, memory_order_relaxed);
    return true;
}

static size_t used_acq(const ring_buf_t *rb)
{
    ring_buf_t *m = (ring_buf_t *)rb;
    size_t head = atomic_load_explicit(&m->head, memory_order_acquire);
    size_t tail = atomic_load_explicit(&m->tail, memory_order_acquire);
    return head - tail;
}

static void copy_in(ring_buf_t *rb, size_t head, const uint8_t *data,
                    size_t n)
{
    for (size_t i = 0; i < n; i++) {
        rb->buf[(head + i) & rb->mask] = data[i];
    }
    atomic_store_explicit(&rb->head, head + n, memory_order_release);
}

size_t ring_write(ring_buf_t *rb, const uint8_t *data, size_t len)
{
    size_t head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    size_t tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    size_t space = rb->cap - (head - tail);
    size_t n = len < space ? len : space;
    copy_in(rb, head, data, n);
    if (n < len) {
        atomic_fetch_add_explicit(&rb->dropped, (unsigned)(len - n),
                                  memory_order_relaxed);
    }
    return n;
}

bool ring_write_all(ring_buf_t *rb, const uint8_t *data, size_t len)
{
    size_t head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    size_t tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    if (rb->cap - (head - tail) < len) {
        atomic_fetch_add_explicit(&rb->dropped, (unsigned)len,
                                  memory_order_relaxed);
        return false;
    }
    copy_in(rb, head, data, len);
    return true;
}

size_t ring_peek(const ring_buf_t *rb, uint8_t *out, size_t max)
{
    ring_buf_t *m = (ring_buf_t *)rb;
    size_t tail = atomic_load_explicit(&m->tail, memory_order_relaxed);
    size_t head = atomic_load_explicit(&m->head, memory_order_acquire);
    size_t used = head - tail;
    size_t n = max < used ? max : used;
    for (size_t i = 0; i < n; i++) {
        out[i] = rb->buf[(tail + i) & rb->mask];
    }
    return n;
}

size_t ring_skip(ring_buf_t *rb, size_t n)
{
    size_t tail = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    size_t head = atomic_load_explicit(&rb->head, memory_order_acquire);
    size_t used = head - tail;
    if (n > used) {
        n = used;
    }
    atomic_store_explicit(&rb->tail, tail + n, memory_order_release);
    return n;
}

size_t ring_read(ring_buf_t *rb, uint8_t *out, size_t max)
{
    size_t n = ring_peek(rb, out, max);
    return ring_skip(rb, n);
}

size_t ring_purge(ring_buf_t *rb)
{
    return ring_skip(rb, (size_t)-1);
}

size_t ring_used(const ring_buf_t *rb)
{
    return used_acq(rb);
}

size_t ring_free(const ring_buf_t *rb)
{
    return rb->cap - used_acq(rb);
}

uint32_t ring_dropped(const ring_buf_t *rb)
{
    return atomic_load_explicit(&((ring_buf_t *)rb)->dropped,
                                memory_order_relaxed);
}
