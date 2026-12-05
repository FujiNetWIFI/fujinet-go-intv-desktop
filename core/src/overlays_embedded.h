/*
 * The keypad overlay cards compiled into the binary, generated from
 * data/overlays/ by tools/overlays/embed-overlays.py. Empty tables (all
 * counts 0) in a WITH_INTV_OVERLAYS=OFF build. Read only by overlay.c.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTV_OVERLAYS_EMBEDDED_H
#define INTV_OVERLAYS_EMBEDDED_H

#include <stdint.h>

typedef struct {
    const char *jpg;     /* the JPEG file, byte for byte */
    unsigned len;
    short crop[4];       /* the card's outline in it: x0, y0, x1, y1 inclusive */
} intv_overlay_image;

typedef struct {
    const char *title;   /* sorted case-insensitively */
    short left, right;   /* intv_overlay_images index; right -1 = none */
} intv_overlay_card;

typedef struct {
    uint32_t crc;        /* sorted */
    short card;
} intv_overlay_crc;

typedef struct {
    const char *name;    /* raw: overlay.c normalises it */
    short card;
    signed char prio;    /* 0 alias, 1 title, 2 game_name, 3 name_list */
} intv_overlay_name;

extern const intv_overlay_image intv_overlay_images[];
extern const intv_overlay_card intv_overlay_cards[];
extern const intv_overlay_crc intv_overlay_crcs[];
extern const intv_overlay_name intv_overlay_names[];
extern const int intv_overlay_image_count;
extern const int intv_overlay_card_count;
extern const int intv_overlay_crc_count;
extern const int intv_overlay_name_count;

#endif /* INTV_OVERLAYS_EMBEDDED_H */
