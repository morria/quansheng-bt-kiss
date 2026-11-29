/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * BLE transfer-unit sizing. A notification or write carries at most
 * ATT_MTU - 3 bytes. The BLE-KISS API lets a KISS frame span several
 * transfer units and lets one unit carry the end of one frame and the start
 * of the next, so chunking is a plain byte split; the receiver reassembles
 * with a KISS decoder as if reading a serial line.
 */
#ifndef CHUNKER_H
#define CHUNKER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_ATT_MTU_MIN     23
#define BLE_ATT_HDR         3
/* Largest notification the firmware builds (ATT MTU 247 -> 244 payload,
 * one LL data-length-extension packet). iOS usually negotiates 185. */
#define BLE_CHUNK_MAX       244

/* Payload per transfer unit for a negotiated ATT MTU, clamped to
 * [20, BLE_CHUNK_MAX]. */
size_t chunk_size_for_mtu(uint16_t mtu);

/* Number of transfer units needed for `len` bytes at `chunk` per unit. */
size_t chunk_count(size_t len, size_t chunk);

/* Length of the unit starting at `offset` (0 when offset >= len). */
size_t chunk_len_at(size_t len, size_t chunk, size_t offset);

#ifdef __cplusplus
}
#endif

#endif /* CHUNKER_H */
