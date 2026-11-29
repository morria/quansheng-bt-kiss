/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ACARS blocks from the radio's ACARS RX app (F4HWN overlay, with the USB
 * output patch). The radio writes each block that passed its checksum as
 *
 *   SOH mode address[7] ack label[2] block-id [STX text] ETX|ETB
 *
 * 7-bit ASCII, parity cleared, no BCS. This module finds blocks in the byte
 * stream, splits the fields, keeps the most recent messages and formats them
 * as JSON (web page) or one text line (BLE terminal). Pure C: host tested.
 */
#ifndef ACARS_H
#define ACARS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ACARS_SOH 0x01
#define ACARS_STX 0x02
#define ACARS_ETX 0x03
#define ACARS_ETB 0x17
#define ACARS_NAK 0x15
#define ACARS_DEL 0x7F

#define ACARS_BLOCK_MAX 240   /* the radio's FRAME_MAX: mode .. ETX          */
#define ACARS_HEADER    12    /* mode + address + ack + label + block id     */
#define ACARS_TEXT_MAX  (ACARS_BLOCK_MAX - ACARS_HEADER - 2) /* STX, ETX */

typedef struct {
    uint32_t seq;            /* 1, 2, 3 ... assigned by the store            */
    uint32_t t_ms;           /* bridge uptime when the block arrived         */
    char mode;
    char reg[8];             /* aircraft address, leading dots removed       */
    char ack;                /* '!' for NAK                                  */
    char label[3];           /* DEL shown as 'd' ("_d" = demand mode)        */
    char block_id;
    bool down;               /* downlink: block id is a digit                */
    bool more;               /* ended with ETB: more blocks follow           */
    char msn[5];             /* downlink message sequence number, or ""      */
    char flight[7];          /* downlink flight id, or ""                    */
    uint8_t text_len;
    char text[ACARS_TEXT_MAX + 1]; /* printable ASCII plus '\n'              */
} acars_msg_t;

/* ---- stream parser ------------------------------------------------------ */

typedef void (*acars_msg_cb)(void *ctx, const acars_msg_t *msg);

typedef struct {
    uint8_t buf[ACARS_BLOCK_MAX];
    uint16_t len;
    bool in_block;
    uint32_t blocks;         /* well-formed blocks delivered                 */
    uint32_t rejected;       /* overlong, 8-bit or malformed                 */
} acars_parser_t;

void acars_parser_init(acars_parser_t *p);
void acars_parser_feed(acars_parser_t *p, const uint8_t *data, size_t len,
                       acars_msg_cb cb, void *ctx);

/* Split one block (mode .. ETX|ETB, no SOH). False if it is not a block. */
bool acars_parse_block(const uint8_t *block, size_t len, acars_msg_t *out);

/* ---- store: the most recent messages ------------------------------------ */

#define ACARS_STORE_CAP 32

typedef struct {
    acars_msg_t msgs[ACARS_STORE_CAP];
    uint32_t next_seq;       /* seq the next message gets; starts at 1       */
} acars_store_t;

void acars_store_init(acars_store_t *s);
/* Copies `msg` in and returns its seq. */
uint32_t acars_store_add(acars_store_t *s, const acars_msg_t *msg,
                         uint32_t t_ms);
/* Oldest stored message with seq > `after`, or NULL. Use to walk forward. */
const acars_msg_t *acars_store_next(const acars_store_t *s, uint32_t after);
uint32_t acars_store_last_seq(const acars_store_t *s);

/* ---- formatting --------------------------------------------------------- */

/* One JSON object. Returns bytes written (no NUL counted), 0 if it does not
 * fit. Worst case is under ACARS_JSON_MAX. */
#define ACARS_JSON_MAX 1700
size_t acars_json(const acars_msg_t *m, char *out, size_t cap);

/* One line for a terminal: "REG FLIGHT LBL blk text\r\n", newlines in the
 * text shown as " | ". Returns bytes written, truncating to fit. */
#define ACARS_LINE_MAX 800
size_t acars_line(const acars_msg_t *m, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ACARS_H */
