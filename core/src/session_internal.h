/*
 * intvsession's private state. Not installed; only session.c, settings.c and
 * paths.c include it.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INTV_SESSION_INTERNAL_H
#define INTV_SESSION_INTERNAL_H

#include <pthread.h>
#include <stdint.h>

#include "intvsession.h"

#define INTV_PATH_MAX 1024

typedef struct setting_kv {
    char *key;
    char *val;
    struct setting_kv *next;
} setting_kv;

struct intvsession {
    char config_dir[INTV_PATH_MAX];
    char data_dir[INTV_PATH_MAX];
    char roms_dir[INTV_PATH_MAX];
    char settings_file[INTV_PATH_MAX];

    setting_kv *settings;
    pthread_mutex_t settings_mtx;
    int settings_dirty;

    int fujinet_port;
    int fujinet_external;      /* dialling a FujiNet that isn't ours */
    char boip_host[64];        /* where jzIntv dials */
    char boip_endpoint[80];    /* "host:port" for display */
    char last_error[256];

    /* ---- FujiNet runtime (fujinet_runtime.c) --------------------------
     * Pure derivations of data_dir, settled in paths_init regardless of
     * whether FujiNet ever actually starts -- see paths.c's own comment on
     * why (mirrors cocosession's paths_init). */
    char fujinet_root[INTV_PATH_MAX];
    char fujinet_config[INTV_PATH_MAX];
    char fujinet_sd[INTV_PATH_MAX];
    char fujinet_data[INTV_PATH_MAX];
    char fujinet_lib[INTV_PATH_MAX];   /* resolved lazily; "" until then */
    char webui_url[64];
    int  fujinet_running;

    void *audio;   /* audio_sdl.c state */

    /* ECS forced ON at the last start (the Controllers window's 4 handsets,
     * pad sides 2 and 3); ecs_started says whether there was a start. */
    int ecs_on;
    int ecs_started;

    /* ---- gamepad hot-plug (gamepad_sdl.c) --------------------------------
     * The last connect / disconnect as toast text; the generation carries
     * across a restart so a frontend's baseline never goes stale, and a
     * restarted thread's first scan (which re-finds the same pads) is no
     * hot-plug. */
    pthread_mutex_t pad_event_mtx;
    char pad_event[128];
    unsigned pad_gen_base;
    int pad_restarted;

    /* ---- ECS keyboard held keys (intvsession_ecs_key_event) -------------
     * Which ECS key each currently-held HOST key asserted, so the release
     * can clear that one rather than whatever the key resolves to at
     * release time -- see intvsession_ecs_key_event's own comment on why
     * those differ. Keyed by that function's `host_key`, not by the keysym,
     * for the reason spelled out there. host_key 0 marks a free slot; a
     * caller passing 0 substitutes its keysym before reaching here.
     *
     * 16 is far more than a keyboard can hold down at once through a matrix
     * that ghosts the way pads.c models the ECS's own doing, let alone more
     * than anyone types with.
     *
     * No lock: every writer is a frontend key handler on the UI thread,
     * the same thread that already writes the intv global directly through
     * intv_host_ecs_key. */
    struct {
        uint32_t host_key;
        uint16_t key;      /* an intvsession_ecs_key */
    } ecs_held[16];

    /* ---- keypad overlay cards (overlay.c) ---------------------------------
     * The game as recorded by a start or a FujiNet push (the push from the
     * emulator thread), and what the UI thread last resolved it to. All
     * under overlay_mtx. */
    pthread_mutex_t overlay_mtx;
    unsigned overlay_epoch;       /* bumped by each start, stop and push */
    unsigned overlay_resolved;    /* the epoch the fields below are for */
    unsigned overlay_gen;         /* intvsession_overlay_generation */
    int overlay_has_game;
    uint32_t overlay_crc, overlay_bin_crc;
    char overlay_name[256];       /* the boot path or cart file */
    int overlay_forced;           /* INTV_OVERLAY's card, -1 none, -2 unset */
    int overlay_shown_game;       /* resolved: a game (or forced) */
    int overlay_auto;             /* resolved: the automatic card or -1 */
    int overlay_choice;           /* resolved: the pick */
    int overlay_card;             /* resolved: the card in effect or -1 */
    char overlay_key[300];        /* the pick's settings key, "" no game */
};

void settings_init(struct intvsession *s);
void settings_free_all(struct intvsession *s);

int paths_init(struct intvsession *s, const char *config_dir,
              const char *data_dir);
/* Locates libfujinet.{so,dylib}/fujinet.dll and provisions the runtime tree
 * (fnconfig.ini + data/ + SD/) on first run. Returns 0 on success, -1 if no
 * runtime is available (not fatal to the session -- see fujinet_start). */
int paths_provision_fujinet(struct intvsession *s);

/* paths.c file helpers, shared with roms.c and media.c. */
int mkdir_p(const char *path);
int is_file(const char *path);
int copy_file(const char *src, const char *dst);

void session_set_error(struct intvsession *s, const char *fmt, ...);
/* A gamepad connect / disconnect, as toast text (session.c). */
void session_gamepad_event(struct intvsession *s, const char *text);

/* ---- fujinet_runtime.c ---------------------------------------------- */
int  fujinet_start(struct intvsession *s);
void fujinet_stop(struct intvsession *s);
/* Blocks (up to timeout_ms) until something is accepting connections on
 * the BoIP port -- see fujinet_runtime.c's own comment on why start()
 * returning is not enough to know the listener is actually up yet. */
int  fujinet_wait_for_boip(struct intvsession *s, int timeout_ms);
int  fujinet_copy_log(struct intvsession *s, char *dst, int max);
/* Overlays FujiNet's (mono) SAM speech audio onto buf in place, saturating.
 * nsamples/rate describe buf, which -- unlike the CoCo port's stereo XRoar
 * mix -- is already mono, matching jzIntv's own single PSG channel, so no
 * channel widening is needed here. */
void fujinet_mix_audio(struct intvsession *s, int16_t *buf, int nsamples,
                       int rate);

/* ---- audio_sdl.c ------------------------------------------------------ */
int  audio_start(struct intvsession *s);
void audio_stop(struct intvsession *s);

#endif /* INTV_SESSION_INTERNAL_H */
