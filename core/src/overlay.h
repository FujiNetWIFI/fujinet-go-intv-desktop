/*
 * overlay -- the keypad overlay cards (intvsession.h): recognising the
 * running game and picking its card. Private to the session.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTV_OVERLAY_H
#define INTV_OVERLAY_H

#include <stddef.h>
#include <stdint.h>

struct intvsession;

/* Session lifetime: init installs the FujiNet boot hook (intv_host.h) and
 * reads INTV_OVERLAY; free removes the hook. */
void overlay_init(struct intvsession *s);
void overlay_free(struct intvsession *s);
/* A start: with a cartridge file, that file is the game; without (CONFIG),
 * there is none until a push. A stop: no game. UI thread. */
void overlay_on_start(struct intvsession *s, const char *cart_path);
void overlay_on_stop(struct intvsession *s);
/* The boot hook (emulator thread): a FujiNet push finished. */
void overlay_on_push(const uint8_t *image, size_t len, const char *boot_path,
                     void *ctx);

/* Lookups, exposed for overlay_test. A card index, or -1. */
int  overlay_find_crc(uint32_t crc);
int  overlay_find_name(const char *name);
int  overlay_find_title(const char *title);
/* The file-name normaliser: last path part, %XX decoded, extension and
 * (...) [...] {...} tags dropped, & as "and", lower-case letters and digits
 * separated by single spaces, a leading / trailing "the" dropped. */
void overlay_normalise(const char *in, char *out, size_t outsz);

/* stb_image_impl.c: RGB, 3 bytes a pixel. */
unsigned char *overlay_jpeg_decode(const unsigned char *data, int len,
                                   int *w, int *h);
void overlay_jpeg_free(unsigned char *rgb);

#endif /* INTV_OVERLAY_H */
