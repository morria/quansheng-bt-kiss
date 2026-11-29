/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "chunker.h"

size_t chunk_size_for_mtu(uint16_t mtu)
{
    if (mtu < BLE_ATT_MTU_MIN) {
        mtu = BLE_ATT_MTU_MIN;
    }
    size_t n = (size_t)mtu - BLE_ATT_HDR;
    return n > BLE_CHUNK_MAX ? BLE_CHUNK_MAX : n;
}

size_t chunk_count(size_t len, size_t chunk)
{
    if (chunk == 0) {
        return 0;
    }
    return (len + chunk - 1) / chunk;
}

size_t chunk_len_at(size_t len, size_t chunk, size_t offset)
{
    if (offset >= len) {
        return 0;
    }
    size_t left = len - offset;
    return left < chunk ? left : chunk;
}
