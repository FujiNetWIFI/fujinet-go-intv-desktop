/*
 * hwopts_test -- verifies intv_host_start's ecs/ivoice/pal options actually
 * reach jzIntv's cfg_t intv global (the argv it builds gets parsed into
 * these fields by cfg_init -- see intv_host.c's own comment on why this is
 * the argv route, not a struct-field one).
 *
 * Same white-box approach as pad_test.c: reads intv.ecs_enable/ivc_enable/
 * pal_mode/stic.pal/speed.periph.min_tick directly, one intv_host_start per
 * case (each case gets its own fresh ROM dir + emulator thread, since
 * intv_host_stop/start is the only way to change these -- there is no live
 * reconfiguration API, matching the plan's choice of the boring stop/start
 * over jzIntv's own risky do_reload path).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "lzoe/lzoe.h"
#include "file/file.h"
#include "periph/periph.h"
#include "cp1600/cp1600.h"
#include "mem/mem.h"
#include "ecs/ecs.h"
#include "icart/icart.h"
#include "bincfg/bincfg.h"
#include "bincfg/legacy.h"
#include "pads/pads.h"
#include "pads/pads_cgc.h"
#include "pads/pads_intv2pc.h"
#include "avi/avi.h"
#include "gfx/gfx.h"
#include "gfx/palette.h"
#include "snd/snd.h"
#include "ay8910/ay8910.h"
#include "demo/demo.h"
#include "stic/stic.h"
#include "speed/speed.h"
#include "debug/debug_.h"
#include "debug/debug_if.h"
#include "event/event.h"
#include "ivoice/ivoice.h"
#include "jlp/jlp.h"
#include "fujinet/fujinet.h"
#include "locutus/locutus_adapt.h"
#include "cheat/cheat.h"
#include "cfg/mapping.h"
#include "cfg/cfg.h"

#include "intv_host.h"
#include "roms_embedded.h"
#include "test_tmpdir.h"
#include "symbols.h"

static int failed = 0;

static void check(const char *what, long got, long want)
{
    if (got != want)
    {
        fprintf(stderr, "hwopts_test: %s: got %ld, want %ld\n", what, got,
                want);
        failed = 1;
    }
}

/* One case's own ROM dir (ECS needs ecs.bin materialised there by
 * intv_host_provision_roms, which intv_host_start calls itself) and a fresh
 * boot/settle/stop cycle. */
/* A stand-in TutorVision EXEC: the stock exec.bin followed by 8 KB of $FF.
 * jzIntv decides "INTV88 / TutorVision" from the 16 KB size alone (cfg.c's
 * exec_type 2), and Zbiciak suggests exactly this padding for trying INTV88
 * mode without a WBEXEC dump -- so no TutorVision ROM bytes are needed. */
static int forge_wbexec(const char *rom_dir)
{
    char path[1100];
    unsigned char buf[16384];
    FILE *f;

    if (intv_host_provision_roms(rom_dir) != 0)
        return -1;
    snprintf(path, sizeof(path), "%s/exec.bin", rom_dir);
    f = fopen(path, "rb");
    if (!f || fread(buf, 1, 8192, f) != 8192)
    {
        if (f) fclose(f);
        return -1;
    }
    fclose(f);
    memset(buf + 8192, 0xFF, 8192);
    snprintf(path, sizeof(path), "%s/wbexec.bin", rom_dir);
    f = fopen(path, "wb");
    if (!f || fwrite(buf, 1, sizeof(buf), f) != sizeof(buf))
    {
        if (f) fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

static int run_case_machine(int ecs, int ivoice, int pal, int machine,
                            int with_wbexec);

static int run_case(int ecs, int ivoice, int pal)
{
    return run_case_machine(ecs, ivoice, pal, INTV_MACHINE_INTELLIVISION, 0);
}

static int run_case_machine(int ecs, int ivoice, int pal, int machine,
                            int with_wbexec)
{
    char rom_dir[1024];
    test_tmp_template(rom_dir, sizeof(rom_dir), "intv-hwopts-test-");
    if (!mkdtemp(rom_dir))
    {
        perror("mkdtemp");
        return -1;
    }
    if (with_wbexec && forge_wbexec(rom_dir) != 0)
    {
        fprintf(stderr, "hwopts_test: could not write wbexec.bin\n");
        return -1;
    }

    intv_host_opts opts = {
        .rom_dir = rom_dir,
        .fujinet_host = "127.0.0.1",
        .fujinet_port = 65503,
        .ecs = ecs,
        .ivoice = ivoice,
        .pal = pal,
        .machine = machine,
    };
    if (intv_host_start(&opts) != 0)
    {
        if (!with_wbexec && machine == INTV_MACHINE_TUTORVISION)
            return 1; /* refused, as it should be */
        fprintf(stderr, "hwopts_test: intv_host_start failed\n");
        return -1;
    }
    usleep(50000); /* let cfg_init finish before reading intv.* */
    return 0;
}

int main(void)
{
    if (intv_embedded_rom_count == 0)
    {
        fprintf(stderr, "hwopts_test: no embedded ROMs "
                        "(build -DWITH_INTV_ROMS=ON) -- SKIP\n");
        return 77;
    }

    /* ECS off, Intellivoice off, NTSC: today's unchanged default shape. */
    if (run_case(INTV_HW_OFF, INTV_HW_OFF, 0) != 0)
        return 1;
    check("default ecs_enable", intv.ecs_enable, 0);
    check("default ivc_enable", intv.ivc_enable, 0);
    check("default pal_mode", intv.pal_mode, 0);
    check("default stic.pal", intv.stic.pal, 0);
    /* The stock machine: AY-3-8900 STIC, 64 GRAM cards, stock regions. */
    check("stock stic.type", intv.stic.type, STIC_8900);
    check("stock gram_size", intv.stic.gram_size, 0);
    check("stock region map", intvsym_tutorvision(), 0);
    intv_host_stop();

    /* ECS on. */
    if (run_case(INTV_HW_ON, INTV_HW_OFF, 0) != 0)
        return 1;
    check("ecs_enable", intv.ecs_enable, 1);
    intv_host_stop();

    /* Intellivoice on. */
    if (run_case(INTV_HW_OFF, INTV_HW_ON, 0) != 0)
        return 1;
    check("ivc_enable", intv.ivc_enable, 1);
    intv_host_stop();

    /* PAL: pal_mode, the STIC's own copy of it, and speed.c's tick bounds
     * (14934 NTSC vs 19968 PAL, per cfg.c's speed_init call -- see
     * intv_host.h's own comment on where these numbers come from). */
    if (run_case(INTV_HW_OFF, INTV_HW_OFF, 1) != 0)
        return 1;
    check("pal_mode", intv.pal_mode, 1);
    check("stic.pal", intv.stic.pal, 1);
    check("speed min_tick", intv.speed.periph.min_tick, 19968);
    check("speed max_tick", intv.speed.periph.max_tick, 19968);
    intv_host_stop();

    /* TutorVision without wbexec.bin: refused before jzIntv sees it. */
    check("TutorVision without wbexec.bin refused",
          run_case_machine(INTV_HW_OFF, INTV_HW_OFF, 0,
                           INTV_MACHINE_TUTORVISION, 0), 1);

    /* TutorVision: a 16 KB EXEC puts jzIntv in INTV88 mode -- STIC1A,
     * 256-card GRAM ($0FF8 card mask), System RAM to $04FF. */
    if (run_case_machine(INTV_HW_OFF, INTV_HW_ON, 0,
                         INTV_MACHINE_TUTORVISION, 1) != 0)
        return 1;
    check("TutorVision stic.type", intv.stic.type, STIC_STIC1A);
    check("TutorVision gram_size", intv.stic.gram_size, 2);
    check("TutorVision gram_mask", intv.stic.gram_mask, 0x0FF8);
    check("TutorVision keeps Intellivoice", intv.ivc_enable, 1);
    check("TutorVision region map", intvsym_tutorvision(), 1);
    intv_host_stop();

    /* A stock console with the 2K GRAM mod: --gramsize=2, ordinary STIC. */
    if (run_case_machine(INTV_HW_OFF, INTV_HW_OFF, 0,
                         INTV_MACHINE_GRAM256, 0) != 0)
        return 1;
    check("GRAM256 stic.type", intv.stic.type, STIC_8900);
    check("GRAM256 gram_size", intv.stic.gram_size, 2);
    check("GRAM256 region map", intvsym_tutorvision(), 0);
    intv_host_stop();

    if (failed)
    {
        fprintf(stderr, "hwopts_test: FAILED\n");
        return 1;
    }
    printf("hwopts_test: OK\n");
    return 0;
}
