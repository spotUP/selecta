/* play <song> --output <id> --seconds <n> [--volume <0..100>] [--rate <hz>] [--resample <name>] [--record <dir>]
 * (T16): drives a real output (coreaudio) from the engine. The output owns
 * the clock; OUT_PUMP blocks until the requested frames have been played.
 * Prints `callbacks=K frames=F` from the output's own stats. Exit 77 when the
 * output cannot open because the machine has no output device. */
#include <selecta/engine.h>
#include <selecta/output.h>
#include <selecta/registry.h>

#include "cli.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_mark_audio;

/* Runs on the output's audio thread: the first call marks it. A clockless sink (SEL_OUT_CLOCKLESS) pulls inside
 * OUT_PUMP on the command thread, which also destroys the engine, so it is not marked (I216). */
static uint32_t audio_pull(void* ctx, int16_t* stereo, uint32_t frames) {
    static int marked;
    if (g_mark_audio && !marked) {
        sel_engine_mark_audio_thread((sel_engine*)ctx);
        marked = 1;
    }
    return sel_cli_engine_pull(ctx, stereo, frames);
}

static void play_sink(void* ctx, const sel_message* evt) {
    (void)ctx;
    (void)evt;
}

int sel_cli_play(int argc, char** argv) {
    const sel_host* host = sel_host_default();
    sel_cli_output o;
    sel_engine* e;
    void* out;
    const char* id = NULL;
    const char* record = NULL;
    unsigned long volume = 100;
    unsigned long rate = 0, seconds = 10; /* 0: the output's preferred rate */
    uint32_t resampler = 1; /* linear */
    uint32_t total, played = 0, callbacks = 0, frames = 0;
    const sel_tag* st;
    int i;

    if (argc < 1) {
        fputs("play: song path missing\n", stderr);
        return 2;
    }
    for (i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--output") == 0) {
            id = argv[i + 1];
        } else if (strcmp(argv[i], "--seconds") == 0) {
            seconds = strtoul(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--volume") == 0) {
            volume = strtoul(argv[i + 1], NULL, 10); /* I1144: a test plays at 0 so nothing is heard */
        } else if (strcmp(argv[i], "--record") == 0) {
            record = argv[i + 1]; /* I196c: OPTION record_to <dir> before OPEN */
        } else if (strcmp(argv[i], "--rate") == 0) {
            rate = strtoul(argv[i + 1], NULL, 10);
        } else {
            fprintf(stderr, "play: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    if (id == NULL) {
        fputs("play: --output <id> is required\n", stderr);
        return 2;
    }

    sel_cli_registry_init(host);
    if (!sel_cli_find_output("play", id, &o) || o.stats == NULL) {
        return 1;
    }
    sel_cli_set_record_dir(record);
    if (rate == 0) {
        rate = sel_registry_output_rate(o.hooks, sel_machine_probe(host));
    }
    e = sel_cli_start_song("play", host, argv[0], (uint32_t)rate, resampler);
    if (e == NULL) {
        return 1;
    }
    if (volume != 100) {
        char line[24];
        char pool[64];
        snprintf(line, sizeof line, "VOLUME %lu", volume);
        (void)sel_engine_send_line(e, line, pool, sizeof pool);
    }
    sel_engine_set_output(e, o.hooks);
    out = o.open(host, (uint32_t)rate, 2);
    if (out == NULL) {
        sel_engine_destroy(e);
        fputs("play: no output device\n", stderr);
        return 77;
    }
    g_mark_audio = sel_tag_find(o.hooks, SEL_OUT_CLOCKLESS, 0) == 0;
    o.set_source(out, audio_pull, e);
    sel_engine_output_opened(e, out);

    total = (uint32_t)(seconds * rate);
    while (played < total) {
        uint32_t got = o.pump(out, total - played);
        if (got == 0) {
            break;
        }
        played += got;
    }
    for (st = o.stats(out); st->tag != SEL_TAG_END; st++) {
        if (st->tag == SEL_OUT_STAT_FRAMES) {
            frames = (uint32_t)st->value;
        } else if (st->tag == SEL_OUT_STAT_CALLBACKS) {
            callbacks = (uint32_t)st->value;
        }
    }
    (void)sel_engine_pump(e, play_sink, NULL); /* applies the visual delay the output latency asks for (I1042) */
    {
        sel_engine_stats es;
        sel_engine_stats_get(e, &es);
        printf("callbacks=%u frames=%u out_latency_ms=%u viz_delay_blocks=%u tv_delay_blocks=%u\n", (unsigned)callbacks, (unsigned)frames,
               (unsigned)es.out_latency_ms, (unsigned)es.viz_delay_blocks, (unsigned)es.tv_delay_blocks);
    }
    o.close(out);
    sel_engine_destroy(e);
    return played == total ? 0 : 1;
}
