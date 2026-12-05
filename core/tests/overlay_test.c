/*
 * overlay_test -- the keypad overlay cards: the bundle decodes, the running
 * game is recognised (CRC, a .rom's .bin CRC, the file name), the FujiNet
 * boot edge, and the per-game pick. No ROMs, no emulator: the push hook is
 * called directly. With WITH_INTV_OVERLAYS=OFF only the pure parts run.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "icart/icartrom.h"
#include "intv_cartid.h"
#include "intvsession.h"
#include "overlay.h"
#include "overlays_embedded.h"
#include "test_tmpdir.h"
#include "fujinet/fuji_mailbox.h"

static int failed;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        failed = 1;
}

static void set_env(const char *k, const char *v)
{
#ifdef _WIN32
    _putenv_s(k, v ? v : "");
#else
    if (v)
        setenv(k, v, 1);
    else
        unsetenv(k);
#endif
}

static int fold_cmp(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int x = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        int y = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (x != y)
            return x - y;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int card_of(const char *title)
{
    int i;
    for (i = 0; i < intvsession_overlay_count(); i++)
        if (!strcmp(intvsession_overlay_title(i), title))
            return i;
    return -1;
}

/* The pixel at (mm_x, mm_y) on a decoded card. */
static uint32_t at_mm(const uint32_t *px, int w, int h, float mm_x, float mm_y)
{
    int x = (int)(mm_x * (float)w / 55.6f), y = (int)(mm_y * (float)h / 90.4f);
    return px[y * w + x];
}

static void test_normalise(void)
{
    static const struct { const char *in, *out; } k[] = {
        { "tnfs://apps.irata.online/Intellivision/Games/NFL_Football.rom", "nfl football" },
        { "Utopia (USA, Europe).int", "utopia" },
        { "NFL%20Football.bin", "nfl football" },
        { "C:\\Games\\Shark! Shark! [b1].bin", "shark shark" },
        { "Swords & Serpents.rom", "swords and serpents" },
        { "The Jetsons' Ways with Words, The", "jetsons ways with words" },
        { "\x01\x02" "Armor_Battle.rom", "armor battle" },
        { "", "" },
    };
    char out[256];
    size_t i;
    int ok = 1;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        overlay_normalise(k[i].in, out, sizeof(out));
        if (strcmp(out, k[i].out)) {
            printf("  normalise \"%s\" -> \"%s\", want \"%s\"\n", k[i].in, out, k[i].out);
            ok = 0;
        }
    }
    check(ok, "the file-name normaliser");
}

static void test_cartid(void)
{
    static uint16_t seg_a[0x100], seg_b[0x200];
    icartrom_t *rom = calloc(1, sizeof(*rom));
    uint8_t bin[(0x100 + 0x200) * 2];
    uint8_t *img;
    uint32_t size = 0, crc_bin, crc_rom, bin_crc, dummy;
    int i, is_rom;

    for (i = 0; i < 0x100; i++)
        seg_a[i] = (uint16_t)(0x1234 + i * 7);
    for (i = 0; i < 0x200; i++)
        seg_b[i] = (uint16_t)(0x0ABC ^ (i * 13));
    for (i = 0; i < 0x100; i++) {
        bin[2 * i] = (uint8_t)(seg_a[i] >> 8);
        bin[2 * i + 1] = (uint8_t)seg_a[i];
    }
    for (i = 0; i < 0x200; i++) {
        bin[0x200 + 2 * i] = (uint8_t)(seg_b[i] >> 8);
        bin[0x200 + 2 * i + 1] = (uint8_t)seg_b[i];
    }
    icartrom_init(rom);
    icartrom_addseg(rom, seg_a, 0x5000, 0x100, ICARTROM_READ, 0);
    icartrom_addseg(rom, seg_b, 0xD000, 0x200, ICARTROM_READ, 0);
    img = icartrom_genrom(rom, &size, ICART);
    check(img && size > 53, "a synthetic .rom");
    if (!img) {
        free(rom);
        return;
    }
    check(intv_cart_crcs(bin, sizeof(bin), &crc_bin, &dummy) == 0 && dummy == 0,
          "a .bin is not a .rom: no bin CRC");
    is_rom = intv_cart_crcs(img, size, &crc_rom, &bin_crc);
    check(is_rom == 1 && bin_crc == crc_bin && crc_rom != crc_bin,
          "a .rom's bin CRC is the CRC of the .bin it was made from");
    check(intv_cart_crcs(NULL, 0, &crc_rom, &bin_crc) == -1, "no image");
    free(img);
    free(rom);
}

static void test_edge(void)
{
    intv_boot_edge_state w;
    char a, b;
    int fires = 0, pct;
    memset(&w, 0, sizeof(w));
    for (pct = 0; pct < 100; pct += 33)
        fires += intv_boot_edge(&w, FUJI_BOOT_OPENING + 1, pct, 100, &a);
    fires += intv_boot_edge(&w, FUJI_BOOT_MAPPING, 100, 100, &a);
    check(fires == 1, "0 -> 99 -> mapping 100% fires once");
    check(!intv_boot_edge(&w, FUJI_BOOT_MAPPING, 100, 100, &a), "a steady 100% does not fire");
    check(intv_boot_edge(&w, FUJI_BOOT_MAPPING, 100, 200, &a), "a new image at 100% fires");
    check(intv_boot_edge(&w, FUJI_BOOT_MAPPING, 100, 200, &b), "a new buffer at 100% fires");
    memset(&w, 0, sizeof(w));
    check(!intv_boot_edge(&w, FUJI_BOOT_MAPPING, 100, 0, NULL), "an empty push does not fire");
    check(!intv_boot_edge(&w, FUJI_BOOT_FAILED, 100, 200, &a), "a failed push does not fire");
}

static void test_bundle(void)
{
    int i, ok = 1, sorted = 1, nfl, utopia, micro;
    for (i = 0; i < intv_overlay_image_count; i++) {
        int w = 0, h = 0;
        uint32_t *px = intvsession_overlay_decode(i, &w, &h);
        float aspect = h ? (float)w / (float)h : 0.0f;
        if (!px || aspect < 0.60f || aspect > 0.64f) {
            printf("  image %d: %dx%d\n", i, w, h);
            ok = 0;
        }
        intvsession_overlay_free(px);
    }
    check(ok, "every bundled card decodes to its crop, aspect 0.60-0.64");
    check(intvsession_overlay_count() == 203, "203 cards");
    for (i = 1; i < intvsession_overlay_count(); i++) {
        const char *a = intvsession_overlay_title(i - 1), *b = intvsession_overlay_title(i);
        int c = fold_cmp(a, b);
        if (c > 0 || (c == 0 && strcmp(a, b) >= 0))
            sorted = 0;
    }
    check(sorted && !intvsession_overlay_title(intvsession_overlay_count()),
          "titles sorted, unique, NULL past the end");

    nfl = card_of("NFL Football");
    utopia = card_of("Utopia");
    micro = card_of("Microsurgeon");
    check(nfl >= 0 && utopia >= 0 && micro >= 0, "NFL Football, Utopia, Microsurgeon are there");
    if (nfl < 0 || utopia < 0 || micro < 0)
        return;

    /* Channel order and orientation: NFL's key 5 face is blue, Utopia's
     * card orange. */
    {
        int w, h;
        uint32_t *px = intvsession_overlay_decode(intv_overlay_cards[nfl].left, &w, &h);
        uint32_t p = px ? at_mm(px, w, h, 23.0f, 42.73f) : 0;
        int r = (int)(p >> 16 & 255), b = (int)(p & 255);
        check(px && b > r + 60, "NFL Football key 5 is blue (RGB order, right way up)");
        intvsession_overlay_free(px);
        px = intvsession_overlay_decode(intv_overlay_cards[utopia].left, &w, &h);
        p = px ? at_mm(px, w, h, 3.0f, 20.0f) : 0;
        r = (int)(p >> 16 & 255);
        b = (int)(p & 255);
        check(px && r > b + 80, "Utopia's card is orange");
        intvsession_overlay_free(px);
    }

    check(overlay_find_crc(0x4B91CF16u) == nfl, "CRC 4B91CF16 is NFL Football");
    check(overlay_find_crc(0x6E6E6700u) == nfl, "its name_list sibling 6E6E6700 too");
    check(overlay_find_crc(0x00BE8BBAu) == card_of("Astrosmash"), "CRC 00BE8BBA is Astrosmash");
    check(overlay_find_crc(0xE806AD91u) == micro, "CRC E806AD91 is Microsurgeon");
    check(overlay_find_crc(0x12345678u) < 0 && overlay_find_crc(0) < 0, "an unknown CRC is none");
    check(intv_overlay_cards[micro].right >= 0 && intv_overlay_cards[nfl].right < 0,
          "Microsurgeon has a right card, NFL Football not");

    {
        static const struct { const char *name, *title; } k[] = {
            { "tnfs://apps.irata.online/Intellivision/Games/NFL_Football.rom", "NFL Football" },
            { "Baseball.rom", "Major League Baseball" },
            { "Basketball.rom", "NBA Basketball" },
            { "Bowling.rom", "PBA Bowling" },
            { "Boxing.rom", "Boxing" },
            { "Golf.rom", "PGA Golf" },
            { "Soccer.rom", "NASL Soccer" },
            { "Hockey.rom", "NHL Hockey" },
            { "Tennis.rom", "Tennis" },
            { "Football.bin", "NFL Football" },
            { "Armor_Battle.rom", "Armor Battle" },
            { "Auto_Racing.rom", "Auto Racing" },
            { "Frog_Bog.rom", "Frog Bog" },
            { "Sea_Battle.rom", "Sea Battle" },
            { "Shark_Shark.rom", "Shark! Shark!" },
            { "SNAFU.rom", "SNAFU" },
            { "Utopia.rom", "Utopia" },
            { "Utopia (USA, Europe).int", "Utopia" },
            { "NFL%20Football.bin", "NFL Football" },
            { "\x01\x02/Games/Astrosmash.bin", "Astrosmash" },
        };
        size_t i2;
        int ok2 = 1;
        for (i2 = 0; i2 < sizeof(k) / sizeof(k[0]); i2++) {
            int c = overlay_find_name(k[i2].name);
            if (c < 0 || strcmp(intvsession_overlay_title(c), k[i2].title)) {
                printf("  name \"%s\" -> %s\n", k[i2].name,
                       c < 0 ? "(none)" : intvsession_overlay_title(c));
                ok2 = 0;
            }
        }
        check(ok2, "file names find their cards, the netplay names too");
        check(overlay_find_name("") < 0 && overlay_find_name("CONFIG") < 0 &&
              overlay_find_name("Unknown.rom") < 0, "no card for \"\", CONFIG, Unknown.rom");
    }
}

static void test_session(const char *config_dir, const char *data_dir)
{
    intvsession_paths paths = { .config_dir = config_dir, .data_dir = data_dir };
    intvsession *s;
    static uint8_t junk[4096];
    unsigned g0, g1;
    int nfl = card_of("NFL Football"), micro = card_of("Microsurgeon");
    char name[128];
    size_t i;

    for (i = 0; i < sizeof(junk); i++)
        junk[i] = (uint8_t)(i * 31 + 7);

    set_env("INTV_OVERLAY", NULL);
    s = intvsession_new(&paths);
    check(s != NULL, "a session");
    if (!s)
        return;
    g0 = intvsession_overlay_generation(s);
    check(intvsession_overlay_card(s) == -1 && !intvsession_overlay_game(s, name, sizeof(name)) &&
          intvsession_overlay_image(s, 0) == -1, "no game, no card");
    check(intvsession_overlay_choose(s, INTVSESSION_OVERLAY_NONE) == -1, "no pick without a game");

    /* A netplay build: an unknown CRC, found by its boot path. */
    overlay_on_push(junk, sizeof(junk), "tnfs://apps.irata.online/Intellivision/Games/NFL_Football.rom", s);
    g1 = intvsession_overlay_generation(s);
    check(g1 != g0 && intvsession_overlay_card(s) == nfl && intvsession_overlay_auto(s) == nfl &&
          intvsession_overlay_choice(s) == INTVSESSION_OVERLAY_AUTO, "a push of NFL_Football.rom shows NFL Football");
    check(intvsession_overlay_game(s, name, sizeof(name)) && !strcmp(name, "NFL_Football.rom"),
          "the game's name is the boot path's last part");
    check(intvsession_overlay_image(s, 0) == intv_overlay_cards[nfl].left &&
          intvsession_overlay_image(s, 1) == intv_overlay_cards[nfl].left &&
          intvsession_overlay_image(s, 3) == intv_overlay_cards[nfl].left,
          "no right card: every side gets the left one");
    overlay_on_push(junk, sizeof(junk), "tnfs://apps.irata.online/Intellivision/Games/NFL_Football.rom", s);
    check(intvsession_overlay_generation(s) == g1, "the same push again changes nothing");

    /* The pick: None, remembered for this game by name. */
    check(intvsession_overlay_choose(s, INTVSESSION_OVERLAY_NONE) == 0 &&
          intvsession_overlay_image(s, 0) == -1 && intvsession_overlay_generation(s) != g1,
          "None hides the card");
    check(!strcmp(intvsession_get_str(s, "overlay_pick:name:nfl football", ""), "none"),
          "the pick is stored by name for an unknown CRC");

    /* Microsurgeon by CRC: a right card for sides 1 and 3. */
    overlay_on_push(junk, 64, "whatever.bin", s);
    check(intvsession_overlay_card(s) == -1, "an unknown game has no card");
    check(intvsession_overlay_choose(s, micro) == 0 && intvsession_overlay_card(s) == micro &&
          intvsession_overlay_choice(s) == micro, "a card picked by hand for an unknown game");
    check(intvsession_overlay_image(s, 0) == intv_overlay_cards[micro].left &&
          intvsession_overlay_image(s, 1) == intv_overlay_cards[micro].right &&
          intvsession_overlay_image(s, 2) == intv_overlay_cards[micro].left &&
          intvsession_overlay_image(s, 3) == intv_overlay_cards[micro].right,
          "a right card for the right hand controllers (sides 1 and 3)");

    overlay_on_start(s, NULL);
    check(intvsession_overlay_card(s) == -1 && !intvsession_overlay_game(s, NULL, 0),
          "a start into CONFIG: no game, no card");
    intvsession_free(s);

    /* The pick survives a restart. */
    s = intvsession_new(&paths);
    overlay_on_push(junk, sizeof(junk), "NFL_Football.rom", s);
    check(s && intvsession_overlay_choice(s) == INTVSESSION_OVERLAY_NONE &&
          intvsession_overlay_card(s) == -1 && intvsession_overlay_auto(s) == nfl,
          "None is remembered across sessions");
    check(intvsession_overlay_choose(s, INTVSESSION_OVERLAY_AUTO) == 0 &&
          intvsession_overlay_card(s) == nfl, "Automatic again");
    intvsession_free(s);

    /* INTV_OVERLAY forces a card, even in CONFIG. */
    set_env("INTV_OVERLAY", "Microsurgeon");
    s = intvsession_new(&paths);
    check(s && intvsession_overlay_card(s) == micro && intvsession_overlay_game(s, name, sizeof(name)),
          "INTV_OVERLAY forces its card with no game");
    intvsession_free(s);
    set_env("INTV_OVERLAY", "0x4B91CF16");
    s = intvsession_new(&paths);
    check(s && intvsession_overlay_card(s) == nfl, "INTV_OVERLAY by CRC");
    intvsession_free(s);
    set_env("INTV_OVERLAY", NULL);
}

int main(void)
{
    char config_dir[1024], data_dir[1024];

    test_normalise();
    test_cartid();
    test_edge();
    if (intvsession_overlay_count() == 0) {
        printf("no bundled cards (WITH_INTV_OVERLAYS=OFF): pure parts only\n");
        return failed;
    }
    test_bundle();

    test_tmp_template(config_dir, sizeof(config_dir), "intv-overlay-test-cfg-");
    test_tmp_template(data_dir, sizeof(data_dir), "intv-overlay-test-data-");
    if (!mkdtemp(config_dir) || !mkdtemp(data_dir)) {
        perror("mkdtemp");
        return 1;
    }
    test_session(config_dir, data_dir);
    return failed;
}
