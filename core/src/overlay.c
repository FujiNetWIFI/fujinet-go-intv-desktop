/*
 * overlay -- the keypad overlay cards: which card the running game takes,
 * and the per-game pick. See intvsession.h for the contract and
 * data/overlays/README.md for where the cards come from.
 *
 * Threads. The FujiNet boot hook (overlay_on_push) runs on the emulator
 * thread: it only records what was pushed (two CRCs and the boot path) and
 * bumps an epoch, under overlay_mtx. Everything else is the UI thread's:
 * each getter resolves a new epoch lazily (manifest lookups, the settings
 * store), still under overlay_mtx. Lock order: overlay_mtx, then the
 * settings lock; nothing here ever waits on the emulator thread.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "overlay.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "intv_cartid.h"
#include "intv_host.h"
#include "intvsession.h"
#include "overlays_embedded.h"
#include "session_internal.h"

/* ---- the name table, normalised once -------------------------------------- */

typedef struct {
    char *key;       /* normalised */
    char *flat;      /* normalised, spaces removed */
    short card;
    signed char prio;
} name_entry;

static name_entry *s_names;
static int s_name_count;
static pthread_once_t s_names_once = PTHREAD_ONCE_INIT;

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void overlay_normalise(const char *in, char *out, size_t outsz)
{
    char buf[512];
    const char *p, *base = in ? in : "";
    size_t n = 0, o = 0, i;
    int depth = 0, space = 0;
    char *dot;

    if (!outsz)
        return;
    out[0] = '\0';
    for (p = base; *p; p++)
        if (*p == '/' || *p == '\\')
            base = p + 1;

    /* %XX decoded, printable ASCII only. */
    for (p = base; *p && n < sizeof(buf) - 1; p++) {
        int c = (unsigned char)*p;
        if (c == '%' && hexval(p[1]) >= 0 && hexval(p[2]) >= 0) {
            c = hexval(p[1]) * 16 + hexval(p[2]);
            p += 2;
        }
        if (c >= 0x20 && c < 0x7F)
            buf[n++] = (char)c;
    }
    buf[n] = '\0';

    /* An extension: a dot and 1-5 letters or digits at the end. */
    dot = strrchr(buf, '.');
    if (dot && dot[1]) {
        size_t len = strlen(dot + 1);
        int ok = len <= 5;
        for (i = 1; ok && dot[i]; i++)
            ok = isalnum((unsigned char)dot[i]) != 0;
        if (ok)
            *dot = '\0';
    }

    for (p = buf; *p && o + 5 < outsz; p++) {
        int c = (unsigned char)*p;
        if (c == '(' || c == '[' || c == '{') {
            depth++;
            continue;
        }
        if (c == ')' || c == ']' || c == '}') {
            if (depth > 0)
                depth--;
            space = 1;
            continue;
        }
        if (depth > 0)
            continue;
        if (c == '&') {
            if (o)
                out[o++] = ' ';
            memcpy(out + o, "and", 3);
            o += 3;
            space = 1;
            continue;
        }
        if (isalnum(c)) {
            if (space && o)
                out[o++] = ' ';
            space = 0;
            out[o++] = (char)tolower(c);
        } else {
            space = 1;
        }
    }
    out[o] = '\0';

    if (!strncmp(out, "the ", 4))
        memmove(out, out + 4, strlen(out + 4) + 1);
    o = strlen(out);
    if (o >= 4 && !strcmp(out + o - 4, " the"))
        out[o - 4] = '\0';
}

static void flatten(const char *in, char *out)
{
    for (; *in; in++)
        if (*in != ' ')
            *out++ = *in;
    *out = '\0';
}

static void add_name(int *cap, const char *raw, int card, int prio)
{
    char key[256], flat[256];
    overlay_normalise(raw, key, sizeof(key));
    if (!key[0])
        return;
    flatten(key, flat);
    if (s_name_count == *cap) {
        int ncap = *cap ? *cap * 2 : 512;
        name_entry *grown = realloc(s_names, (size_t)ncap * sizeof(*grown));
        if (!grown)
            return;
        s_names = grown;
        *cap = ncap;
    }
    s_names[s_name_count].key = strdup(key);
    s_names[s_name_count].flat = strdup(flat);
    s_names[s_name_count].card = (short)card;
    s_names[s_name_count].prio = (signed char)prio;
    if (s_names[s_name_count].key && s_names[s_name_count].flat)
        s_name_count++;
}

static void build_names(void)
{
    int cap = 0, i;
    for (i = 0; i < intv_overlay_card_count; i++)
        add_name(&cap, intv_overlay_cards[i].title, i, 1);
    for (i = 0; i < intv_overlay_name_count; i++)
        add_name(&cap, intv_overlay_names[i].name, intv_overlay_names[i].card,
                 intv_overlay_names[i].prio);
}

/* ---- lookups ------------------------------------------------------------- */

int overlay_find_crc(uint32_t crc)
{
    int lo = 0, hi = intv_overlay_crc_count - 1;
    if (!crc)
        return -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t v = intv_overlay_crcs[mid].crc;
        if (v == crc)
            return intv_overlay_crcs[mid].card;
        if (v < crc)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

int overlay_find_name(const char *name)
{
    char key[256], flat[256];
    int pass, i, best = -1, best_prio = 99;

    pthread_once(&s_names_once, build_names);
    overlay_normalise(name, key, sizeof(key));
    if (!key[0])
        return -1;
    flatten(key, flat);
    /* As written first; then with the spaces gone ("qbert", "sharkshark"). */
    for (pass = 0; pass < 2 && best < 0; pass++)
        for (i = 0; i < s_name_count; i++) {
            const char *k = pass ? s_names[i].flat : s_names[i].key;
            if (strcmp(k, pass ? flat : key) == 0 &&
                s_names[i].prio < best_prio) {
                best = s_names[i].card;
                best_prio = s_names[i].prio;
            }
        }
    return best;
}

int overlay_find_title(const char *title)
{
    int i;
    if (!title)
        return -1;
    for (i = 0; i < intv_overlay_card_count; i++)
        if (strcmp(intv_overlay_cards[i].title, title) == 0)
            return i;
    return -1;
}

/* ---- the session's state ------------------------------------------------- */

/* The forced card from INTV_OVERLAY: a title, a name, or 0x and a CRC. */
static int forced_card(const char *v)
{
    int c;
    if (!v || !v[0])
        return -1;
    if ((v[0] == '0') && (v[1] == 'x' || v[1] == 'X'))
        return overlay_find_crc((uint32_t)strtoul(v + 2, NULL, 16));
    c = overlay_find_title(v);
    return c >= 0 ? c : overlay_find_name(v);
}

void overlay_init(struct intvsession *s)
{
    const char *env = getenv("INTV_OVERLAY");
    pthread_mutex_init(&s->overlay_mtx, NULL);
    s->overlay_auto = -1;
    s->overlay_choice = INTVSESSION_OVERLAY_AUTO;
    s->overlay_card = -1;
    s->overlay_forced = -2;
    if (env && env[0]) {
        s->overlay_forced = forced_card(env);
        if (s->overlay_forced < 0)
            fprintf(stderr, "INTV_OVERLAY: no card \"%s\"\n", env);
    }
    s->overlay_epoch = 1;
    intv_host_set_boot_hook(overlay_on_push, s);
}

void overlay_free(struct intvsession *s)
{
    intv_host_clear_boot_hook(s);
    pthread_mutex_destroy(&s->overlay_mtx);
}

static void set_game_locked(struct intvsession *s, int has_game, uint32_t crc,
                            uint32_t bin_crc, const char *name)
{
    s->overlay_has_game = has_game;
    s->overlay_crc = crc;
    s->overlay_bin_crc = bin_crc;
    snprintf(s->overlay_name, sizeof(s->overlay_name), "%s", name ? name : "");
    s->overlay_epoch++;
}

void overlay_on_push(const uint8_t *image, size_t len, const char *boot_path,
                     void *ctx)
{
    struct intvsession *s = ctx;
    uint32_t crc = 0, bin_crc = 0;
    if (!s)
        return;
    intv_cart_crcs(image, len, &crc, &bin_crc);
    pthread_mutex_lock(&s->overlay_mtx);
    set_game_locked(s, 1, crc, bin_crc, boot_path);
    pthread_mutex_unlock(&s->overlay_mtx);
}

void overlay_on_start(struct intvsession *s, const char *cart_path)
{
    uint32_t crc = 0, bin_crc = 0;
    int has_game = 0;

    if (cart_path && cart_path[0]) {
        FILE *f = fopen(cart_path, "rb");
        has_game = 1;
        if (f) {
            /* The largest Intellivision image is well under 2 MB. */
            const size_t max = 4u << 20;
            uint8_t *buf = malloc(max);
            if (buf) {
                size_t n = fread(buf, 1, max, f);
                intv_cart_crcs(buf, n, &crc, &bin_crc);
                free(buf);
            }
            fclose(f);
        }
    }
    pthread_mutex_lock(&s->overlay_mtx);
    set_game_locked(s, has_game, crc, bin_crc, has_game ? cart_path : "");
    pthread_mutex_unlock(&s->overlay_mtx);
}

void overlay_on_stop(struct intvsession *s)
{
    pthread_mutex_lock(&s->overlay_mtx);
    set_game_locked(s, 0, 0, 0, "");
    pthread_mutex_unlock(&s->overlay_mtx);
}

/* The settings key this game's pick is stored under. */
static void game_key_locked(struct intvsession *s, int crc_card)
{
    char norm[200];
    if (crc_card >= 0) {
        uint32_t crc = overlay_find_crc(s->overlay_crc) >= 0
                           ? s->overlay_crc : s->overlay_bin_crc;
        snprintf(s->overlay_key, sizeof(s->overlay_key),
                 "overlay_pick:crc:%08X", (unsigned)crc);
        return;
    }
    overlay_normalise(s->overlay_name, norm, sizeof(norm));
    if (norm[0])
        snprintf(s->overlay_key, sizeof(s->overlay_key),
                 "overlay_pick:name:%s", norm);
    else
        snprintf(s->overlay_key, sizeof(s->overlay_key),
                 "overlay_pick:crc:%08X", (unsigned)s->overlay_crc);
}

static int pick_from_settings_locked(struct intvsession *s)
{
    char val[256];
    const char *v;
    int c;

    /* intvsession_get_str returns the store's own pointer: copy it while
     * nothing else can replace it (the store has its own lock, taken and
     * dropped inside; a concurrent set of the same key is a UI-thread call
     * like this one). */
    v = intvsession_get_str(s, s->overlay_key, "");
    snprintf(val, sizeof(val), "%s", v ? v : "");
    if (!val[0])
        return INTVSESSION_OVERLAY_AUTO;
    if (strcmp(val, "none") == 0)
        return INTVSESSION_OVERLAY_NONE;
    c = overlay_find_title(val);
    return c >= 0 ? c : INTVSESSION_OVERLAY_AUTO;
}

static void publish_locked(struct intvsession *s, int has_game, int autoc,
                           int choice)
{
    int card = -1;
    if (has_game) {
        if (choice >= 0)
            card = choice;
        else if (choice == INTVSESSION_OVERLAY_AUTO)
            card = autoc;
    }
    if (has_game != s->overlay_shown_game || autoc != s->overlay_auto ||
        choice != s->overlay_choice || card != s->overlay_card)
        s->overlay_gen++;
    s->overlay_shown_game = has_game;
    s->overlay_auto = autoc;
    s->overlay_choice = choice;
    s->overlay_card = card;
}

static void refresh_locked(struct intvsession *s)
{
    int has_game, autoc = -1, crc_card = -1, choice = INTVSESSION_OVERLAY_AUTO;

    if (s->overlay_resolved == s->overlay_epoch)
        return;
    s->overlay_resolved = s->overlay_epoch;

    has_game = s->overlay_has_game;
    if (s->overlay_forced != -2) {
        /* INTV_OVERLAY: that card, game or no game. */
        has_game = 1;
        autoc = s->overlay_forced;
    } else if (has_game) {
        crc_card = overlay_find_crc(s->overlay_crc);
        if (crc_card < 0)
            crc_card = overlay_find_crc(s->overlay_bin_crc);
        autoc = crc_card >= 0 ? crc_card : overlay_find_name(s->overlay_name);
    }
    if (has_game) {
        if (s->overlay_forced != -2)
            snprintf(s->overlay_key, sizeof(s->overlay_key),
                     "overlay_pick:forced");
        else
            game_key_locked(s, crc_card);
        choice = s->overlay_forced != -2 ? INTVSESSION_OVERLAY_AUTO
                                         : pick_from_settings_locked(s);
    } else {
        s->overlay_key[0] = '\0';
    }
    publish_locked(s, has_game, autoc, choice);
}

/* ---- the public API (intvsession.h) -------------------------------------- */

int intvsession_overlay_count(void)
{
    return intv_overlay_card_count;
}

const char *intvsession_overlay_title(int card)
{
    if (card < 0 || card >= intv_overlay_card_count)
        return NULL;
    return intv_overlay_cards[card].title;
}

unsigned intvsession_overlay_generation(intvsession *s)
{
    unsigned g;
    if (!s)
        return 0;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    g = s->overlay_gen;
    pthread_mutex_unlock(&s->overlay_mtx);
    return g;
}

int intvsession_overlay_game(intvsession *s, char *dst, int dstsz)
{
    int has;
    const char *base;
    const char *p;
    if (dst && dstsz > 0)
        dst[0] = '\0';
    if (!s)
        return 0;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    has = s->overlay_shown_game;
    if (has && dst && dstsz > 0) {
        base = s->overlay_name;
        for (p = base; *p; p++)
            if (*p == '/' || *p == '\\')
                base = p + 1;
        if (!base[0] && s->overlay_forced >= 0)
            base = intv_overlay_cards[s->overlay_forced].title;
        snprintf(dst, (size_t)dstsz, "%s", base);
    }
    pthread_mutex_unlock(&s->overlay_mtx);
    return has;
}

int intvsession_overlay_auto(intvsession *s)
{
    int c;
    if (!s)
        return -1;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    c = s->overlay_auto;
    pthread_mutex_unlock(&s->overlay_mtx);
    return c;
}

int intvsession_overlay_choice(intvsession *s)
{
    int c;
    if (!s)
        return INTVSESSION_OVERLAY_AUTO;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    c = s->overlay_choice;
    pthread_mutex_unlock(&s->overlay_mtx);
    return c;
}

int intvsession_overlay_choose(intvsession *s, int choice)
{
    const char *val;
    if (!s)
        return -1;
    if (choice != INTVSESSION_OVERLAY_AUTO &&
        choice != INTVSESSION_OVERLAY_NONE &&
        (choice < 0 || choice >= intv_overlay_card_count))
        return -1;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    if (!s->overlay_shown_game || !s->overlay_key[0]) {
        pthread_mutex_unlock(&s->overlay_mtx);
        return -1;
    }
    val = choice == INTVSESSION_OVERLAY_AUTO ? ""
        : choice == INTVSESSION_OVERLAY_NONE ? "none"
                                              : intv_overlay_cards[choice].title;
    /* The forced card (INTV_OVERLAY) is not a game: nothing to remember. */
    if (s->overlay_forced == -2)
        intvsession_set_str(s, s->overlay_key, val);
    publish_locked(s, s->overlay_shown_game, s->overlay_auto, choice);
    pthread_mutex_unlock(&s->overlay_mtx);
    return 0;
}

int intvsession_overlay_card(intvsession *s)
{
    int c;
    if (!s)
        return -1;
    pthread_mutex_lock(&s->overlay_mtx);
    refresh_locked(s);
    c = s->overlay_card;
    pthread_mutex_unlock(&s->overlay_mtx);
    return c;
}

int intvsession_overlay_image(intvsession *s, int side)
{
    int c = intvsession_overlay_card(s);
    if (c < 0 || side < 0 || side > 3)
        return -1;
    if ((side & 1) && intv_overlay_cards[c].right >= 0)
        return intv_overlay_cards[c].right;
    return intv_overlay_cards[c].left;
}

uint32_t *intvsession_overlay_decode(int image, int *w, int *h)
{
    const intv_overlay_image *im;
    unsigned char *rgb;
    uint32_t *px;
    int iw = 0, ih = 0, cw, ch, x, y;

    if (w) *w = 0;
    if (h) *h = 0;
    if (image < 0 || image >= intv_overlay_image_count)
        return NULL;
    im = &intv_overlay_images[image];
    rgb = overlay_jpeg_decode((const unsigned char *)im->jpg, (int)im->len,
                              &iw, &ih);
    if (!rgb)
        return NULL;
    if (im->crop[2] >= iw || im->crop[3] >= ih) {
        overlay_jpeg_free(rgb);
        return NULL;
    }
    cw = im->crop[2] - im->crop[0] + 1;
    ch = im->crop[3] - im->crop[1] + 1;
    px = malloc((size_t)cw * (size_t)ch * sizeof(*px));
    if (px) {
        for (y = 0; y < ch; y++) {
            const unsigned char *src =
                rgb + ((size_t)(y + im->crop[1]) * (size_t)iw +
                       (size_t)im->crop[0]) * 3;
            uint32_t *dst = px + (size_t)y * (size_t)cw;
            for (x = 0; x < cw; x++, src += 3)
                dst[x] = 0xFF000000u | ((uint32_t)src[0] << 16) |
                         ((uint32_t)src[1] << 8) | src[2];
        }
        if (w) *w = cw;
        if (h) *h = ch;
    }
    overlay_jpeg_free(rgb);
    return px;
}

void intvsession_overlay_free(uint32_t *pixels)
{
    free(pixels);
}
