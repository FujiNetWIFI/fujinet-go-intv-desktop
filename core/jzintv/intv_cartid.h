/*
 * intv_cartid -- what a cartridge image is, for the keypad overlay lookup
 * (core/src/overlay.c): its CRCs, and the boot edge that says a FujiNet
 * push just finished.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTV_CARTID_H
#define INTV_CARTID_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* *crc = the CRC-32 of the whole image (jzIntv's file_crc32, the CRC its
 * name list and jzIntvImGui key on). When the image is a .rom (an
 * Intellicart/CC3 header image icartrom_decode accepts), *bin_crc = the CRC
 * of the .bin it was made from, best effort: its readable, non-bankswitched
 * pages in address order as big-endian words. Otherwise *bin_crc = 0.
 * Returns 1 for a .rom, 0 otherwise, -1 for no image. */
int intv_cart_crcs(const uint8_t *data, size_t len, uint32_t *crc,
                   uint32_t *bin_crc);

/* The FujiNet boot edge: fires (returns 1) on the frame the mailbox first
 * reads "mapping, 100%" (a push mapped and the console reset into it), and
 * again whenever the pushed image changes while it still reads so. Pure:
 * the caller passes the mailbox bytes and the push buffer. */
typedef struct {
    int done;
    size_t len;
    const void *buf;
} intv_boot_edge_state;

int intv_boot_edge(intv_boot_edge_state *w, int boot_state, int boot_pct,
                   size_t rom_len, const void *rom_buf);

#ifdef __cplusplus
}
#endif

#endif /* INTV_CARTID_H */
