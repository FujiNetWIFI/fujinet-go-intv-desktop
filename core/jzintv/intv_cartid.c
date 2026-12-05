/*
 * intv_cartid -- see intv_cartid.h.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "intv_cartid.h"

#include <stdlib.h>

#include "config.h"
#include "misc/crc32.h"
#include "icart/icartrom.h"
#include "metadata/metadata.h"
#include "fujinet/fuji_mailbox.h"

int intv_cart_crcs(const uint8_t *data, size_t len, uint32_t *crc,
                   uint32_t *bin_crc)
{
    icartrom_t *rom;
    uint32_t c = 0xFFFFFFFFu;
    int is_rom = 0;

    *crc = 0;
    *bin_crc = 0;
    if (!data || !len || len > 0x7FFFFFFF)
        return -1;
    *crc = crc32_block(0xFFFFFFFFu, data, (int)len) ^ 0xFFFFFFFFu;

    /* A .rom carries a header icartrom_decode validates (segment table and
     * CRCs), so it does not claim a .bin by accident; the same probe
     * fujinet_apply_rom uses, and the same 53-byte floor. */
    if (len < 53)
        return 0;
    rom = (icartrom_t *)calloc(1, sizeof(*rom));
    if (!rom)
        return 0;
    icartrom_init(rom);
    if (icartrom_decode(rom, data, (int)len, 0, 1) >= 0) {
        is_rom = 1;
        for (unsigned pg = 0; pg < 256; pg++) {
            const unsigned bit = 1u << (pg & 31);
            if (!(rom->readable[pg >> 5] & bit) ||
                (rom->dobanksw[pg >> 5] & bit) ||
                (rom->writable[pg >> 5] & bit))
                continue;
            for (unsigned i = 0; i < 256; i++) {
                const uint16_t w = rom->image[(pg << 8) | i];
                c = crc32_update(c, (uint8_t)(w >> 8));
                c = crc32_update(c, (uint8_t)w);
            }
        }
        *bin_crc = c ^ 0xFFFFFFFFu;
    }
    if (rom->metadata)
        free_game_metadata(rom->metadata);
    free(rom);
    return is_rom;
}

int intv_boot_edge(intv_boot_edge_state *w, int boot_state, int boot_pct,
                   size_t rom_len, const void *rom_buf)
{
    const int done = boot_state == FUJI_BOOT_MAPPING && boot_pct == 100;
    int fire = 0;

    if (done && (!w->done || rom_len != w->len || rom_buf != w->buf))
        fire = rom_len > 0;
    w->done = done;
    w->len = rom_len;
    w->buf = rom_buf;
    return fire;
}
