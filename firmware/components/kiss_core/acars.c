/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "acars.h"

#include <string.h>

/* ---- parsing ------------------------------------------------------------ */

static char printable(uint8_t c)
{
    return (c >= 32 && c < 127) ? (char)c : ' ';
}

static void copy_field(char *out, const uint8_t *in, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        out[i] = printable(in[i]);
    }
    out[n] = '\0';
}

static void rtrim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && s[n - 1] == ' ') {
        s[--n] = '\0';
    }
}

bool acars_parse_block(const uint8_t *b, size_t len, acars_msg_t *m)
{
    /* Shortest block: 12 header bytes + ETX. */
    if (len < ACARS_HEADER + 1 || len > ACARS_BLOCK_MAX) {
        return false;
    }
    uint8_t end = b[len - 1];
    if (end != ACARS_ETX && end != ACARS_ETB) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (b[i] & 0x80) {
            return false;
        }
    }
    /* Text, when there is any, is introduced by STX right after the header. */
    if (len > ACARS_HEADER + 1 && b[ACARS_HEADER] != ACARS_STX) {
        return false;
    }

    memset(m, 0, sizeof *m);
    m->mode = printable(b[0]);

    /* Address: 7 characters, right-justified, padded with leading dots. */
    size_t a = 1;
    while (a < 7 && b[a] == '.') {
        a++;
    }
    copy_field(m->reg, b + a, 8 - a);
    rtrim(m->reg);

    m->ack = b[8] == ACARS_NAK ? '!' : printable(b[8]);
    m->label[0] = printable(b[9]);
    m->label[1] = b[10] == ACARS_DEL ? 'd' : printable(b[10]);
    m->label[2] = '\0';
    m->block_id = printable(b[11]);
    m->down = b[11] >= '0' && b[11] <= '9';
    m->more = end == ACARS_ETB;

    size_t t0 = ACARS_HEADER + 1;       /* first text byte               */
    size_t t1 = len - 1;                /* one past the last text byte   */
    if (len <= ACARS_HEADER + 1) {
        t0 = t1 = len;                  /* no text                       */
    }
    /* Downlinks start their text with a 4-character message sequence number
     * and the 6-character flight id. */
    if (m->down && t1 - t0 >= 10) {
        copy_field(m->msn, b + t0, 4);
        copy_field(m->flight, b + t0 + 4, 6);
        rtrim(m->flight);
        t0 += 10;
    }

    size_t out = 0;
    for (size_t i = t0; i < t1 && out < ACARS_TEXT_MAX; i++) {
        uint8_t c = b[i];
        if (c == '\r' || c == '\n') {
            if (out > 0 && m->text[out - 1] != '\n') {
                m->text[out++] = '\n';  /* CR LF and blank lines collapse */
            }
            continue;
        }
        m->text[out++] = printable(c);
    }
    while (out > 0 && (m->text[out - 1] == ' ' || m->text[out - 1] == '\n')) {
        out--;
    }
    m->text[out] = '\0';
    m->text_len = (uint8_t)out;
    return true;
}

void acars_parser_init(acars_parser_t *p)
{
    memset(p, 0, sizeof *p);
}

void acars_parser_feed(acars_parser_t *p, const uint8_t *data, size_t len,
                       acars_msg_cb cb, void *ctx)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t c = data[i];
        if (c == ACARS_SOH) {
            /* SOH never appears inside a block: always a fresh start. */
            if (p->in_block && p->len > 0) {
                p->rejected++;
            }
            p->in_block = true;
            p->len = 0;
            continue;
        }
        if (!p->in_block) {
            continue;                   /* KISS bytes, noise             */
        }
        if ((c & 0x80) || p->len >= ACARS_BLOCK_MAX) {
            p->in_block = false;
            p->rejected++;
            continue;
        }
        p->buf[p->len++] = c;
        /* ETX/ETB end the block, but not while still inside the header,
         * where 0x03 / 0x17 could only be corruption. */
        if ((c == ACARS_ETX || c == ACARS_ETB) && p->len > ACARS_HEADER) {
            acars_msg_t msg;
            if (acars_parse_block(p->buf, p->len, &msg)) {
                p->blocks++;
                if (cb != NULL) {
                    cb(ctx, &msg);
                }
            } else {
                p->rejected++;
            }
            p->in_block = false;
        }
    }
}

/* ---- store -------------------------------------------------------------- */

void acars_store_init(acars_store_t *s)
{
    memset(s, 0, sizeof *s);
    s->next_seq = 1;
}

uint32_t acars_store_add(acars_store_t *s, const acars_msg_t *msg,
                         uint32_t t_ms)
{
    uint32_t seq = s->next_seq++;
    acars_msg_t *slot = &s->msgs[seq % ACARS_STORE_CAP];
    *slot = *msg;
    slot->seq = seq;
    slot->t_ms = t_ms;
    return seq;
}

uint32_t acars_store_last_seq(const acars_store_t *s)
{
    return s->next_seq - 1;
}

const acars_msg_t *acars_store_next(const acars_store_t *s, uint32_t after)
{
    uint32_t last = s->next_seq - 1;
    if (last == 0 || after >= last) {
        return NULL;
    }
    uint32_t oldest = last >= ACARS_STORE_CAP ? last - ACARS_STORE_CAP + 1 : 1;
    uint32_t want = after + 1 < oldest ? oldest : after + 1;
    return &s->msgs[want % ACARS_STORE_CAP];
}

/* ---- formatting --------------------------------------------------------- */

typedef struct {
    char *out;
    size_t cap, n;
    bool overflow;
} sb_t;

static void sb_putc(sb_t *b, char c)
{
    if (b->n + 1 > b->cap) {
        b->overflow = true;
        return;
    }
    b->out[b->n++] = c;
}

static void sb_puts(sb_t *b, const char *s)
{
    while (*s) {
        sb_putc(b, *s++);
    }
}

static void sb_putu(sb_t *b, uint32_t v)
{
    char tmp[10];
    int k = 0;
    do {
        tmp[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (k) {
        sb_putc(b, tmp[--k]);
    }
}

static void sb_json_str(sb_t *b, const char *s)
{
    static const char hex[] = "0123456789abcdef";
    sb_putc(b, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            sb_putc(b, '\\');
            sb_putc(b, (char)c);
        } else if (c == '\n') {
            sb_puts(b, "\\n");
        } else if (c < 32 || c >= 127) {
            sb_puts(b, "\\u00");
            sb_putc(b, hex[c >> 4]);
            sb_putc(b, hex[c & 15]);
        } else {
            sb_putc(b, (char)c);
        }
    }
    sb_putc(b, '"');
}

static void sb_json_char(sb_t *b, char c)
{
    char s[2] = { c, '\0' };
    sb_json_str(b, s);
}

size_t acars_json(const acars_msg_t *m, char *out, size_t cap)
{
    sb_t b = { out, cap, 0, false };
    sb_puts(&b, "{\"seq\":");
    sb_putu(&b, m->seq);
    sb_puts(&b, ",\"t\":");
    sb_putu(&b, m->t_ms);
    sb_puts(&b, ",\"mode\":");
    sb_json_char(&b, m->mode);
    sb_puts(&b, ",\"reg\":");
    sb_json_str(&b, m->reg);
    sb_puts(&b, ",\"ack\":");
    sb_json_char(&b, m->ack);
    sb_puts(&b, ",\"label\":");
    sb_json_str(&b, m->label);
    sb_puts(&b, ",\"blk\":");
    sb_json_char(&b, m->block_id);
    sb_puts(&b, m->down ? ",\"dir\":\"down\"" : ",\"dir\":\"up\"");
    sb_puts(&b, m->more ? ",\"more\":true" : ",\"more\":false");
    sb_puts(&b, ",\"msn\":");
    sb_json_str(&b, m->msn);
    sb_puts(&b, ",\"flight\":");
    sb_json_str(&b, m->flight);
    sb_puts(&b, ",\"text\":");
    sb_json_str(&b, m->text);
    sb_putc(&b, '}');
    return b.overflow ? 0 : b.n;
}

size_t acars_line(const acars_msg_t *m, char *out, size_t cap)
{
    if (cap < 3) {
        return 0;
    }
    sb_t b = { out, cap - 2, 0, false };   /* keep room for CR LF */
    sb_puts(&b, m->reg[0] ? m->reg : "-");
    sb_putc(&b, ' ');
    sb_puts(&b, m->flight[0] ? m->flight : "-");
    sb_putc(&b, ' ');
    sb_puts(&b, m->label);
    sb_putc(&b, ' ');
    sb_putc(&b, m->block_id);
    sb_putc(&b, m->down ? 'v' : '^');
    if (m->text_len) {
        sb_putc(&b, ' ');
        for (const char *s = m->text; *s; s++) {
            if (*s == '\n') {
                sb_puts(&b, " | ");
            } else {
                sb_putc(&b, *s);
            }
        }
    }
    if (m->more) {
        sb_puts(&b, " ...");
    }
    out[b.n++] = '\r';
    out[b.n++] = '\n';
    return b.n;
}
