/*
 * The JPEG decoder for the keypad overlay cards: stb_image (public domain /
 * MIT, core/third_party/stb), JPEG only, from memory. Built with -w: third
 * party code, kept as released.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include "stb_image.h"

#include "overlay.h"

unsigned char *overlay_jpeg_decode(const unsigned char *data, int len,
                                   int *w, int *h)
{
    int n = 0;
    return stbi_load_from_memory(data, len, w, h, &n, 3);
}

void overlay_jpeg_free(unsigned char *rgb)
{
    stbi_image_free(rgb);
}
