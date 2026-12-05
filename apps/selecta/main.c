/* selecta: the player shell (plan M1.1 phase 5, row I60). Creates the engine,
 * opens an output and a UI plugin, then loops: UI_WAIT, pump the output, pump
 * the engine, hand every event to the UI. The shell holds no playback logic
 * and no drawing.
 *
 *   selecta [--output <id>] [--ui <id>] [--start-dir <dir>]
 *           [--keys <file>] [--screen-dump <file>] [--catalogue <tsv>] [--exec "<command>"]...
 *
 * --catalogue backs the engine with an in-memory library imported from a TSV; each --exec
 * line is sent as a command once the engine is up (T66 uses LIBRARY_SEARCH and VIEW_SOURCE).
 * A positional share link (selecta://... or the DEViLBOX form) is sent as OPEN (T84).
 * *
 * --keys and --screen-dump are passed to the UI, which owns them. On exit it
 * prints `ui_waits=<w> flushes=<f> keys=<k>` and `songs_opened=<s>
 * queue_version=<q>` (the sentinels of test T19). */
#ifdef __amigaos__
#include "amiga_start.h"
#include "startup_error.h"
#endif
#include "shell_pace.h"
#include <selecta/engine.h>
#include <selecta/machine.h>
#include <selecta/output.h>
#include <selecta/protocol.h>
#include <selecta/registry.h>
#include <selecta/ui.h>

#ifndef SEL_NO_CONTROL_SOCKET
#include "ctlsock.h"
#endif
#include "ctlexec.h"
#ifdef __amigaos__
#include "arexx.h"
#endif
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "catalogue.h"
#include "startup_error.h"
#include "console_fallback.h"
#include "integration_host.h"
#include "db.h"
#include "local.h"
#include "share.h"
#include "net/devilbox.h"
#include "net/tls.h"
#include "../../src/engine/evtring.h"
#include "../../src/engine/options.h"
#ifndef __EMSCRIPTEN__
#include "jam/jam_host.h"
static sel_jam_host g_jam_host; /* I1544d: follows the engine's jam session; one guest request per shell turn */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SHELL_TURN_MS 20u
#define SHELL_RESAMPLER 1u /* linear */

/* The open UIs (DUI-P1-2): every `--ui <id>` opens one, each sees every event and takes its turn in the wait loop.
 * Slot 0 is the primary UI; its stats fill the exit lines and UI_SWITCH replaces it (DUI-P1-1). */
#define SHELL_MAX_UIS 4
#define SHELL_MAX_ARGS 256 /* the default-backend argv copy (I1023) holds this many arguments */
typedef struct shell_ui {
    const char* id;
    void* state;
    sel_ui_open_fn open;
    sel_ui_on_event_fn on_event;
    sel_ui_wait_fn wait;
    sel_ui_close_fn close;
    sel_ui_stats_fn stats;
    uint32_t view_styles; /* SEL_UI_VIEW_STYLES: sel_view_style bits the UI offers, 0 the classic three */
    int (*theme)(void* state, const char* path); /* SEL_UI_THEME (I676b), NULL when the UI has none */
    sel_ui_control_fn control; /* SEL_UI_CONTROL (I1013): the ui.* socket verbs, NULL when the UI has none */
} shell_ui;

static shell_ui g_uis[SHELL_MAX_UIS];
static unsigned g_ui_count;
static int g_trace; /* --stats: one stderr line per launch phase (I524b) */
static int g_phase_trace; /* --log or --stats: the phase lines only (I625a); the rest of --stats stays on --stats */
static uint32_t g_trace_t0; /* host clock at main entry; trace lines print ms since this */
#if defined(__amigaos__) || defined(AMIGA)
#include <exec/memory.h>
#include <proto/exec.h>
#endif
static void sel_trace(const sel_host* h, const char* phase) {
    if (g_trace || g_phase_trace) {
#if defined(__amigaos__) || defined(AMIGA)
        /* I1348: free public RAM and its largest block at every phase, so a start-up memory failure shows which phase ate it. */
        fprintf(stderr, "trace t_ms=%u free=%lu largest=%lu %s\n", (unsigned)(h->clock_ms(h) - g_trace_t0),
                (unsigned long)AvailMem(MEMF_PUBLIC), (unsigned long)AvailMem(MEMF_PUBLIC | MEMF_LARGEST), phase);
#else
        fprintf(stderr, "trace t_ms=%u %s\n", (unsigned)(h->clock_ms(h) - g_trace_t0), phase);
#endif
        /* I625a4: the Amiga stderr (libnix) buffers into the --log file; a start that hangs must still leave the line. */
        fflush(stderr);
    }
}
/* I625a: wall clock at main entry, so load-to-main is the difference between this and a system time printed just before
 * the launch in the same shell line (the executable load and relocation happen before main and no host clock sees them). */
#if defined(__amigaos__) || defined(AMIGA)
#include <proto/dos.h>
#include <dos/dos.h>
static void sel_trace_system_time(void) {
    struct DateStamp ds;
    unsigned long secs;
    DateStamp(&ds);
    secs = (unsigned long)ds.ds_Minute * 60UL + (unsigned long)ds.ds_Tick / 50UL;
    fprintf(stderr, "trace system_time=%02lu:%02lu:%02lu.%02lu (hh:mm:ss.hundredths)\n", secs / 3600UL, (secs / 60UL) % 60UL,
            secs % 60UL, ((unsigned long)ds.ds_Tick % 50UL) * 2UL);
}
#else
static void sel_trace_system_time(void) {
    time_t now = time(NULL);
    struct tm* t = localtime(&now);
    if (t != NULL) {
        fprintf(stderr, "trace system_time=%02d:%02d:%02d.00 (hh:mm:ss.hundredths)\n", t->tm_hour, t->tm_min, t->tm_sec);
    }
}
#endif
#if defined(__amigaos__) || defined(AMIGA)
#include <proto/dos.h>
#include <dos/dosextens.h>
static int g_load_probe_data = 1; /* initialised data hunk probe */
static int g_load_probe_bss; /* bss hunk probe */
/* I434j5: log where this binary was loaded (each SegList hunk start and size, plus one code, data and bss symbol), so a crash
 * PC from the reset-loop log can be mapped with m68k nm/objdump on the build. */
static void sel_trace_load_address(void) {
    struct CommandLineInterface* cli = Cli();
    unsigned n = 0;
    if (!g_trace) {
        return;
    }
    fprintf(stderr, "load code_sym=0x%08lX data_sym=0x%08lX bss_sym=0x%08lX\n", (unsigned long)&sel_trace_load_address,
            (unsigned long)(void*)&g_load_probe_data, (unsigned long)(void*)&g_load_probe_bss);
    if (cli != NULL && cli->cli_Module != 0) {
        BPTR seg = cli->cli_Module;
        while (seg != 0 && n < 64) {
            ULONG* p = (ULONG*)BADDR(seg);
            fprintf(stderr, "load hunk %u start=0x%08lX size=%lu\n", n, (unsigned long)(p + 1), (unsigned long)(p[-1] - 8));
            seg = (BPTR)p[0];
            n++;
        }
    }
}
#else
static void sel_trace_load_address(void) {}
#endif
/* Every fatal start-up exit reports through sel_startup_error (stderr, plus a requester on the Amiga without a
 * console, I563); --stats prints the report count so a test can prove the shared path ran. */
#define STARTUP_FAIL(...)                                                                                          \
    do {                                                                                                           \
        unsigned reports_ = sel_startup_error(__VA_ARGS__);                                                        \
        if (g_trace) {                                                                                             \
            fprintf(stderr, "startup_error_reports=%u\n", reports_);                                               \
        }                                                                                                          \
    } while (0)
/* I1348: a low-memory start-up failure names what is free and what Selecta needs (measured: about 9.5 MB of free
 * memory incl. chip for a start to the first screen; 16 MB machines have more room, 8 MB fast machines are tight). */
static const char *sel_memory_state(char *buf, size_t cap) {
#if defined(__amigaos__) || defined(AMIGA)
    snprintf(buf, cap, "%lu KB free, largest block %lu KB; Selecta needs about 10 MB free to start",
             (unsigned long)(AvailMem(MEMF_PUBLIC) / 1024), (unsigned long)(AvailMem(MEMF_PUBLIC | MEMF_LARGEST) / 1024));
#else
    snprintf(buf, cap, "Selecta needs about 10 MB free to start");
#endif
    return buf;
}
static int g_stats; /* --stats: the shell reports what the UIs and prefs did on stdout */

/* ctx[0] = engine (set once it exists), ctx[1] = primary UI state, ctx[2] = integration session. */
static void sink(void* ctx, const sel_message* evt) {
    unsigned u;
    if (evt->id == SEL_EVT_ERROR) {
        fprintf(stderr, "error %s %s\n", evt->args[0].v.s, evt->argc > 1 ? evt->args[1].v.s : "");
    }
    if (g_stats && evt->id == SEL_EVT_PREFS_CHANGED && evt->argc > 1) { /* the reply to PREF_GET and PREF_SET */
        printf("pref %s=%s\n", evt->args[0].v.s, evt->args[1].v.s);
    }
    for (u = 0; u < g_ui_count; u++) {
        if (g_uis[u].on_event != NULL) {
            g_uis[u].on_event(g_uis[u].state, evt);
        }
    }
    sel_int_session_event((sel_int_session*)((void**)ctx)[2], evt);
#ifdef __amigaos__
    if (evt->id == SEL_EVT_SONG_OPENED && ((void**)ctx)[0] != NULL) { /* hook_command (Amiga only, open question 9): one launch per opened song */
        static arexx_hook_stats hook_stats;
        char logline[160];
        const char* script = sel_engine_state((sel_engine*)((void**)ctx)[0])->options[SEL_OPT_HOOK_COMMAND];
        if (arexx_hook_event(1, script, arexx_hook_launch, NULL, &hook_stats, logline, sizeof logline) == 0) {
            fprintf(stderr, "log %s\n", logline);
        }
    }
#endif
}

static int g_mark_audio;
static int g_marked; /* the output's pull thread is marked as the audio thread */
/* I829: one engine pump per shell turn. A clockless run is deterministic (one UI turn per pump), so a posted library read (home, search,
 * folders) lands before the next turn; a paced run never waits for the library (the pump posts and applies the answer on a later turn). */
static uint32_t g_pump_ms_max; /* I906a: longest pump_turn in host clock ms; sees library waits inside cmd_* handlers, which turn_ms_max (desk_wait only) does not */
static uint32_t g_engine_pumps; /* I1082a: pumps run on the engine thread (0 until I1082f moves the pump there) */
/* I1082c: pump events go through the engine -> UI event ring: the sink pushes (strings and tag lists copied into a slot), the UI side of
 * this turn drains it and calls on_event. Today both sides run on this thread (inline_drain: a full ring is drained on the spot, an event
 * too big for a slot is delivered directly); I1082f moves the pump to the engine thread and the drain stays here. */
static sel_evt_ring g_evt_ring;
/* I1374: 256 slots x 2048 bytes = 512 KB; a machine up to 16 MB gets 32 slots (64 KB), a full ring is drained on the spot (inline_drain). */
static uint32_t g_evt_ring_slots = 256u;
static int g_evt_ring_state; /* 0: not opened, 1: open, -1: no memory (events go straight to on_event) */
static uint32_t g_evt_ring_events; /* events that crossed the ring (sentinel evt_ring_events=) */

static void pump_turn(sel_engine* e, int clockless, sel_event_sink on_event, void* ctx) {
    const sel_host* ph = sel_engine_plugin_host(e);
    uint32_t t0 = ph->clock_ms(ph), dt;
    sel_event_sink pump_sink = on_event;
    void* pump_ctx = ctx;

    if (g_evt_ring_state == 0) {
        g_evt_ring_state = sel_evt_ring_init(&g_evt_ring, ph, g_evt_ring_slots, 2048u, on_event, ctx) ? 1 : -1;
        g_evt_ring.inline_drain = 1;
    }
    if (g_evt_ring_state > 0 && on_event != NULL) {
        g_evt_ring.ui = on_event;
        g_evt_ring.ui_ctx = ctx;
        pump_sink = sel_evt_ring_sink;
        pump_ctx = &g_evt_ring;
    }
    if (clockless) (void)sel_engine_pump_reads(e, pump_sink, pump_ctx, 60000u);
    else (void)sel_engine_pump(e, pump_sink, pump_ctx);
    if (pump_sink != on_event) {
        sel_evt_ring_drain(&g_evt_ring);
        g_evt_ring_events = g_evt_ring.pushed;
    }
    dt = ph->clock_ms(ph) - t0;
    if (dt > g_pump_ms_max) g_pump_ms_max = dt;
}

static volatile int g_pumping; /* the shell is inside so.pump: a pull now runs on the main thread, never the audio thread (I684c) */

static uint32_t audio_pull(void* ctx, int16_t* stereo, uint32_t frames) {
    if (g_mark_audio && !g_marked && !g_pumping) { /* a clockless output pumps on the main thread */
        sel_engine_mark_audio_thread((sel_engine*)ctx);
        g_marked = 1;
    } else if (g_marked && g_pumping) { /* I1039: the output moved its pulls onto the pump (AirPlay route path) */
        sel_engine_unmark_audio_thread((sel_engine*)ctx);
        g_marked = 0;
    }
    return sel_engine_render((sel_engine*)ctx, stereo, frames);
}

/* Output handover (I219): a HW-kind replayer (KPlayer) drives Paula itself, so the output closes while it plays
 * and reopens before the next song that needs it. */
typedef struct shell_output {
    sel_out_open_fn open;
    sel_out_close_fn close;
    sel_out_set_source_fn set_source;
    sel_out_pump_fn pump;
    sel_out_flush_fn flush; /* OUT_FLUSH of the open output, or NULL (I1039) */
    const sel_tag* machine;
    const sel_host* host;
    sel_engine* engine;
    uint32_t rate; /* sel_registry_output_rate: the one rate for set_mix, open and the turn length */
    void* out; /* NULL while handed over */
    int paced; /* 0: the output's pump never blocks (SEL_OUT_UNPACED), so the UI wait paces the turn (I684c) */
} shell_output;

static int shell_handover(void* ctx, uint32_t release) {
    shell_output* so = (shell_output*)ctx;
    if (release) {
        if (so->out != NULL) {
            so->close(so->out);
            so->out = NULL;
        }
        return 1;
    }
    if (so->out == NULL) {
        so->out = so->open(so->host, so->rate, 2);
        if (so->out == NULL) {
            return 0;
        }
        g_marked = 0; /* a new pull thread marks itself on its first call */
        so->set_source(so->out, audio_pull, so->engine);
        sel_engine_output_opened(so->engine, so->out);
    }
    return 1; /* so->paced is the same output's: a reopen keeps it */
}

/* I1039: a seek or user song change drops what the output queued ahead of the device. */
static void shell_flush(void* ctx) {
    shell_output* so = (shell_output*)ctx;
    if (so->out != NULL && so->flush != NULL) {
        so->flush(so->out);
    }
}

static const sel_tag* hooks_of(uint32_t kind, const char* id) {
    const sel_tag* desc = sel_registry_find(kind, id);
    return desc != NULL ? sel_plugin_resolve((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0)) : NULL; /* I1193b-M1 */
}

/* Output swap (I532): the engine routes a PCM song while the open output is voice-only (Paula discards PCM), so it
 * asks for a PCM sink by id. Close the open output, open `id` at its own rate, and point it at the engine. */
static int shell_switch_output(void* ctx, const char* id) {
    shell_output* so = (shell_output*)ctx;
    const sel_tag* oh = hooks_of(SEL_PLUGIN_KIND_OUTPUT, id);
    sel_out_open_fn open_fn;
    sel_out_close_fn close_fn;
    sel_out_set_source_fn source_fn;
    sel_out_pump_fn pump_fn;
    uint32_t rate;
    void* out;
    if (oh == NULL) {
        return 0;
    }
    open_fn = (sel_out_open_fn)sel_tag_find(oh, SEL_OUT_OPEN, 0);
    close_fn = (sel_out_close_fn)sel_tag_find(oh, SEL_OUT_CLOSE, 0);
    source_fn = (sel_out_set_source_fn)sel_tag_find(oh, SEL_OUT_SET_SOURCE, 0);
    pump_fn = (sel_out_pump_fn)sel_tag_find(oh, SEL_OUT_PUMP, 0);
    if (!open_fn || !close_fn || !source_fn || !pump_fn) {
        return 0;
    }
    if (so->out != NULL) {
        so->close(so->out);
        so->out = NULL;
    }
    rate = sel_registry_output_rate(oh, so->machine);
    sel_engine_set_mix(so->engine, rate, SHELL_RESAMPLER);
    out = open_fn(so->host, rate, 2);
    if (out == NULL) {
        return 0;
    }
    g_marked = 0; /* a new pull thread marks itself on its first call */
    source_fn(out, audio_pull, so->engine);
    sel_engine_output_opened(so->engine, out);
    so->rate = rate;
    so->open = open_fn;
    so->close = close_fn;
    so->set_source = source_fn;
    so->pump = pump_fn;
    so->flush = (sel_out_flush_fn)sel_tag_find(oh, SEL_OUT_FLUSH, 0);
    so->paced = sel_tag_find(oh, SEL_OUT_UNPACED, 0) == 0;
    so->out = out;
    return 1;
}

/* Default library DB: sel_default_db_path (src/core/config_dir.c), shared with selecta-cli. RADIO-UNDER-SOURCE-8C4F: an
 * explicit --config-dir is the whole config drawer, library.db included, so a run with its own config dir never opens the
 * user's ~/.config/selecta/library.db (sel_library_open makes the drawer when it is missing). */
static const char* default_db_path(const char* config_dir, char* out, size_t cap) {
    size_t n;
    if (config_dir == NULL) {
        return sel_default_db_path(out, cap);
    }
    n = strlen(config_dir);
    if (snprintf(out, cap, "%s%slibrary.db", config_dir,
                 n > 0 && (config_dir[n - 1] == '/' || config_dir[n - 1] == ':') ? "" : "/") >= (int)cap) {
        return NULL;
    }
    return out;
}

static const char* option(int argc, char** argv, const char* name, const char* def) {
    int i;
    for (i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], name) == 0) {
            return argv[i + 1];
        }
    }
    return def;
}

/* I575: the one decision "this is a scripted/test run, not a user session". Scripted runs open no control socket unless
 * SELECTA_SOCKET asks (I573). --keys and --input feed input, --console-frames is the test-only console frame flag
 * (I218e), --output null produces no sound or picture a user could want. The Radios seed (I1397) asks it on every
 * build, Amiga included. */
static int scripted_run(int argc, char** argv, int has_keys, int out_is_null) {
    return has_keys || out_is_null || option(argc, argv, "--input", NULL) != NULL ||
           option(argc, argv, "--console-frames", NULL) != NULL;
}

/* I1023: a launch with no --ui takes the machine default UI (the desktop UI on macOS) only when a person started it by
 * double-click: no terminal on stdin or stdout, and none of the scripted-run markers (--keys, --console-frames, --size,
 * --output). Anything else keeps the text UI, so test and terminal runs never open a window. --input is deliberately not a
 * marker: it is the desktop UI's own script file, so a run that passes it is asking for the desktop. */
static int default_ui_allowed(int argc, char** argv) {
#ifdef __EMSCRIPTEN__
    (void)argc;
    (void)argv;
    return 1; /* I694a: the page is the window; stdio is the page console, never a terminal */
#else
    return !isatty(0) && !isatty(1) && option(argc, argv, "--keys", NULL) == NULL &&
           option(argc, argv, "--console-frames", NULL) == NULL && option(argc, argv, "--size", NULL) == NULL &&
           option(argc, argv, "--output", NULL) == NULL;
#endif
}

/* Fill a slot from the registry; 0 when the id is no UI or lacks a hook. */
static int ui_resolve(const char* id, shell_ui* u) {
    const sel_tag* desc = sel_registry_find(SEL_PLUGIN_KIND_UI, id);
    const sel_tag* h = desc != NULL ? sel_plugin_resolve((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0)) : NULL; /* I1193b-M1 */
    if (h == NULL) {
        return 0;
    }
    /* The registry's own id string: `id` may be a caller's stack buffer (the UI_SWITCH name) that is gone by the next
     * stats line, which printed an empty or garbage id (I521). */
    u->id = (const char*)sel_tag_find(desc, SEL_PLUGIN_ID, 0);
    u->open = (sel_ui_open_fn)sel_tag_find(h, SEL_UI_OPEN, 0);
    u->on_event = (sel_ui_on_event_fn)sel_tag_find(h, SEL_UI_ON_EVENT, 0);
    u->wait = (sel_ui_wait_fn)sel_tag_find(h, SEL_UI_WAIT, 0);
    u->close = (sel_ui_close_fn)sel_tag_find(h, SEL_UI_CLOSE, 0);
    u->stats = (sel_ui_stats_fn)sel_tag_find(h, SEL_UI_STATS, 0);
    u->view_styles = (uint32_t)sel_tag_find(h, SEL_UI_VIEW_STYLES, 0);
    u->theme = (int (*)(void*, const char*))sel_tag_find(h, SEL_UI_THEME, 0);
    u->control = (sel_ui_control_fn)sel_tag_find(h, SEL_UI_CONTROL, 0);
    return u->open != NULL && u->wait != NULL && u->close != NULL;
}

/* I1378b: a UI that is registered but did not resolve is a LoadSeg module missing or broken (Players/sel_<id>_ui, design
 * 2026-11-13-amiga-plugins-on-demand.md item 4): the message names the file to put back. */
static void ui_fail(const char* id) {
#ifdef __amigaos__
    if (sel_registry_find(SEL_PLUGIN_KIND_UI, id) != NULL) {
        STARTUP_FAIL("ui '%s' could not load: Players/sel_%s_ui is missing or not a Selecta module", id, id);
        return;
    }
#endif
    STARTUP_FAIL("ui '%s' is not registered", id);
}

static const sel_tag* ui_stats_of(const shell_ui* u) {
    return u->stats != NULL && u->state != NULL ? u->stats(u->state) : NULL;
}

/* A 64-bit golden hash stat: 16 hex digits, the zero hash when the UI does not report it. */
static const char* stat_hash_str(const sel_tag* stats, uint32_t tag) {
    const char* v = (const char*)sel_tag_find(stats, tag, 0);
    return v != NULL ? v : "0000000000000000";
}

static void send_line(sel_engine* e, void** ctx, const char* line);

/* I674: a positional song path (`selecta --ui mui RAM:meme.mod`). The shell owns it for every UI: it is a plain argument
 * (no leading '-', no KEY=VALUE option word, not a share link, not the value of a `--name value` option) naming a file. */
static int is_song_argument(int argc, char** argv, int a) {
    static const char* const flags[] = {"--stats", "--tokens", "--actions"};
    struct stat sb;
    size_t k;
    (void)argc;
    if (argv[a][0] == '-' || sel_share_is_link(argv[a]) || (strchr(argv[a], '=') != NULL && strpbrk(argv[a], "/:") == NULL)) {
        return 0;
    }
    if (a > 1 && strncmp(argv[a - 1], "--", 2) == 0) {
        for (k = 0; k < sizeof flags / sizeof flags[0]; k++) {
            if (strcmp(argv[a - 1], flags[k]) == 0) {
                break;
            }
        }
        if (k == sizeof flags / sizeof flags[0]) {
            return 0; /* the value of an option */
        }
    }
    return stat(argv[a], &sb) == 0 && S_ISREG(sb.st_mode);
}

/* Start options as KEY=VALUE words (MODE=mini, DUI-P1-3): the one parser (src/engine/options.c, the same as
 * ToolTypes and selecta-cli) validates each word against a scratch prefs table, and the prefs it changed reach the
 * engine as PREF_SET, so the engine and every UI see them as an ordinary pref change. */
static void apply_option_words(sel_engine* e, void** ctx, int argc, char** argv) {
    sel_prefs defaults;
    sel_prefs set;
    sel_opts o;
    int a, id;
    char cmd[300];
    sel_prefs_init(&defaults);
    for (a = 1; a < argc; a++) {
        int r;
        if (argv[a][0] == '-' || strchr(argv[a], '=') == NULL || strpbrk(argv[a], "/:") != NULL) {
            continue;
        }
        sel_prefs_init(&set);
        memset(&o, 0, sizeof o);
        r = sel_opts_apply_word(&set, &o, argv[a]);
        if (r == SEL_OPTS_BAD_VALUE) {
            STARTUP_FAIL("bad option value in '%s'", argv[a]);
        }
        for (id = 0; r == SEL_OPTS_OK && id < SEL_PREF_COUNT; id++) {
            if (strcmp(set.value[id], defaults.value[id]) != 0) {
                snprintf(cmd, sizeof cmd, "PREF_SET %s %s", sel_prefs_key(id), set.value[id]);
                send_line(e, ctx, cmd);
            }
        }
    }
}

/* UI_SWITCH <id> (DUI-P1-1): the primary UI closes and the named one opens in its place. The engine, the queue and
 * the playing song are untouched, so playback continues across the switch. A closed UI's frame count is reported
 * as `ui_closed` because its state is gone at exit. Returns 1 switched, 0 unknown id (nothing changed), -1 the new
 * UI could not open. */
static int ui_switch(const char* id, const sel_ui_open_args* args, void** ctx) {
    shell_ui next;
    shell_ui* cur = &g_uis[0];
    memset(&next, 0, sizeof next);
    if (!ui_resolve(id, &next)) {
        fprintf(stderr, "error ui_unknown %s\n", id);
        return 0;
    }
    printf("ui_closed id=%s frames=%u\n", cur->id, (unsigned)sel_tag_find(ui_stats_of(cur), SEL_UI_STAT_FRAMES, 0));
    cur->close(cur->state);
    cur->state = NULL; /* no event reaches a closed UI while the next one opens */
    if (args->why != NULL && args->why_cap > 0) {
        args->why[0] = '\0';
    }
    next.state = next.open(args);
    if (next.state == NULL) {
        if (args->why != NULL && args->why[0] != '\0') {
            STARTUP_FAIL("the UI '%s' could not open: %s", id, args->why);
        } else {
            STARTUP_FAIL("the UI '%s' could not open", id);
        }
        return -1;
    }
    *cur = next;
    sel_engine_set_ui_view_styles((sel_engine*)ctx[0], next.view_styles);
    ctx[1] = next.state;
    return 1;
}

/* I1311: every caller runs after the UIs open, so the replies and events of the line go through the shell sink to
 * them; pumping into a NULL sink dropped them (the MUI SOURCES reply, the PREFS_CHANGED of option words). */
static void send_line(sel_engine* e, void** ctx, const char* line) {
    char pool[1024];
    if (sel_engine_send_line(e, line, pool, sizeof pool) == SEL_CODEC_OK) {
        sel_engine_pump(e, sink, ctx); /* the pool is gone after this call */
    }
}

/* Control socket (T35): one line in, one reply out. A line that does not parse,
 * or whose command raises ERROR, is answered `ERROR <code> <detail>`; the rest
 * `OK`. Only OK lines count in socket_cmds. */
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
typedef struct ctl_ctx {
    sel_engine* engine;
    void** sink_ctx;
} ctl_ctx;

static void ctl_fwd(void* ctx, const sel_message* evt) {
    sink(((ctl_ctx*)ctx)->sink_ctx, evt);
}

#ifndef __EMSCRIPTEN__
/* I1543b: the Synced Jam follower link runs host lines (SNAPSHOT_QUEUE ...) through the same shared dispatcher. */
static int remote_exec(void* ctx, const char* line, char* reply, size_t cap, int* rc) {
    ctl_ctx* c = ctx;
    return sel_ctl_exec_fwd(c->engine, line, reply, cap, rc, ctl_fwd, c);
}
#endif
#endif
#ifdef __amigaos__
/* ARexx executor: the same shared dispatcher as the socket, so every UI still sees the events (M4-AX-3-2). */
static int arexx_exec(void* ctx, const char* line, char* reply, size_t cap, int* rc) {
    ctl_ctx* c = ctx;
    return sel_ctl_exec_fwd(c->engine, line, reply, cap, rc, ctl_fwd, c);
}
/* I676b/I676c: ARexx THEME [path]. The primary UI checks the file and repaints itself live (SEL_UI_THEME); no reopen. */
static int arexx_theme(void* ctx, const char* path) {
    shell_ui* u = &g_uis[0];
    (void)ctx;
    return u->theme == NULL || u->state == NULL || u->theme(u->state, path) != 0;
}
/* Every way out of the shell loop closes the port through here: an open BEGIN is ended, queued messages get RC 20. */
static void arexx_shutdown(arexx_port* p, ctl_ctx* c) {
    if (p != NULL) {
        arexx_close(p, arexx_exec, c, sel_engine_in_batch(c->engine));
    }
}
#endif
#ifndef SEL_NO_CONTROL_SOCKET
static int ctl_handle(void* ctx, const char* line, char* reply, size_t cap) {
    ctl_ctx* c = ctx;
    char out[SEL_CTL_REPLY_MAX - 8u]; /* room for "OK\n" and "\n." around the result lines */
    int rc;
    const sel_host* ph = sel_engine_plugin_host(c->engine);
    uint32_t t0 = ph->clock_ms(ph), dt;
    if (strncmp(line, "ui.", 3) == 0) { /* I1013: UI verbs go straight to the primary UI, on this (the UI) thread */
        shell_ui* u = &g_uis[0];
        out[0] = '\0';
        if (u->control == NULL || u->state == NULL) {
            snprintf(out, sizeof out, "ui no UI control");
            rc = 1;
        } else {
            rc = u->control(u->state, line + 3, out, sizeof out) != 0;
        }
    } else {
        sel_ctl_exec_fwd(c->engine, line, out, sizeof out, &rc, ctl_fwd, c);
    }
    dt = ph->clock_ms(ph) - t0; /* I906d: a control command runs on the UI thread too; a library wait inside it counts as pump time */
    if (dt > g_pump_ms_max) g_pump_ms_max = dt;
    if (rc != 0) {
        snprintf(reply, cap, "ERROR %s", out);
    } else if (out[0] != '\0') {
        snprintf(reply, cap, "OK\n%s\n.", out);
    } else {
        snprintf(reply, cap, "OK");
    }
    return rc == 0;
}
#endif

/* The shell's loop state, so one turn is a function: the web build runs turns from the browser's main loop (I694a). */
typedef struct shell_loop {
    sel_engine* e;
    int clockless;
    shell_output* so;
    sel_ui_open_args* args;
    void** ctx;
    sel_int_session* isess;
    int ctl_fd;
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
    ctl_ctx* cc;
#endif
#ifdef __amigaos__
    arexx_port* arexx;
#endif
    const sel_host* host;
    uint32_t waits, gap_last_ms, gap_ms_max, wait_ms_min, wait_ms_max;
    int gap_have;
    unsigned socket_cmds;
} shell_loop;

/* One turn of the shell loop: 0 keeps running, 1 ends the run, 2 ends it as an error (main returns 1). */
static int shell_turn(shell_loop* L) {
    sel_engine* e = L->e;
    int clockless = L->clockless;
    shell_output* so = L->so;
    sel_ui_open_args* args = L->args;
    void** ctx = L->ctx;
    sel_int_session* isess = L->isess;
    int ctl_fd = L->ctl_fd;
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
    ctl_ctx* cc = L->cc;
#endif
#ifdef __amigaos__
    arexx_port* arexx = L->arexx;
#endif
    const sel_host* host = L->host;
    unsigned u;
    int r;
    (void)ctl_fd;
    (void)host;
    r = -1;
    for (u = 0; u < g_ui_count; u++) { /* the loop runs while any UI still has a turn to take */
        uint32_t wait_ms = sel_shell_wait_ms(clockless, so->out != NULL, so->paced, SHELL_TURN_MS);
        int wr;
        if (wait_ms < L->wait_ms_min) {
            L->wait_ms_min = wait_ms;
        }
        if (wait_ms > L->wait_ms_max) {
            L->wait_ms_max = wait_ms;
        }
        wr = g_uis[u].wait(g_uis[u].state, wait_ms);
        if (L->waits == 0 && u == 0) {
            sel_trace(host, "first frame shown (first UI wait returned)");
        }
        if (wr > r) {
            r = wr;
        }
        if (u == 0) {
            const sel_host* gh = sel_engine_plugin_host(e);
            uint32_t now = gh->clock_ms(gh);
            if (L->gap_have && now - L->gap_last_ms > L->gap_ms_max) {
                L->gap_ms_max = now - L->gap_last_ms;
            }
            L->gap_last_ms = now;
            L->gap_have = 1;
        }
    }
    pump_turn(e, clockless, sink, ctx); /* a UI_SWITCH key sent during the wait is waiting in the engine */
    {
        char want[16];
        if (sel_engine_take_ui_switch(e, want, sizeof want)) { /* the shell owns the UIs: switch between turns */
            if (ui_switch(want, args, ctx) < 0) {
                #ifdef __amigaos__
                arexx_shutdown(arexx, cc);
                #endif
                return 2;
            }
            return 0;
        }
    }
    if (r < 0 || sel_engine_take_quit(e)) { /* QUIT ends the run like the primary UI's quit key */
        return 1;
    }
    L->waits++;
    if (so->out != NULL) {
        g_pumping = 1;
        so->pump(so->out, so->rate * SHELL_TURN_MS / 1000u);
        g_pumping = 0;
    } else if (clockless) {
        sel_engine_hw_step(e, so->rate * SHELL_TURN_MS / 1000u); /* handed over: the script's time reaches the HW song like a pulled one */
    }
    pump_turn(e, clockless, sink, ctx);
#ifndef __EMSCRIPTEN__
    if (g_jam_host.engine != e) {
        sel_jam_host_init(&g_jam_host, e);
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
        sel_jam_host_set_exec(&g_jam_host, remote_exec, cc);
#endif
    }
    sel_jam_host_turn(&g_jam_host);
#endif
    sel_int_session_poll(isess);
#ifndef SEL_NO_CONTROL_SOCKET
    if (ctl_fd >= 0) {
        L->socket_cmds += (unsigned)sel_ctl_serve(ctl_fd, sel_shell_wait_ms(clockless, so->out != NULL, so->paced, SHELL_TURN_MS), ctl_handle, cc);
    }
#endif
#ifdef __amigaos__
    if (arexx != NULL) { /* the Amiga's control path, polled where the socket is polled (M4-AX-3-2) */
        arexx_poll(arexx, arexx_exec, cc);
    }
#endif
    return 0;
}

#ifdef __EMSCRIPTEN__
int sel_web_mount_storage(void); /* src/core/web/storage.c */
static void shell_web_turn(void* arg) { /* I694a: the desktop UI runs on the browser's main thread, one shell turn per animation frame */
    if (shell_turn((shell_loop*)arg) != 0) {
        emscripten_cancel_main_loop();
    }
}
#endif

#ifdef __amigaos__
/* libnix polls Ctrl-C inside stdio and exit()s on it, which skips the UI close and leaves the RTG screen open (I287).
 * An empty override keeps the signal for the UI's own Wait/SetSignal, which quits through its normal close path. */
void __chkabort(void) {}

static int app_main(int argc, char** argv);

int main(int argc, char** argv) {
    return sel_amiga_run_with_stack(app_main, argc, argv, SEL_AMIGA_STACK_BYTES);
}

static int app_main(int argc, char** argv)
#else
int main(int argc, char** argv)
#endif
{
#ifdef __EMSCRIPTEN__
    sel_web_mount_storage(); /* I694b: config dir, prefs and library.db go to OPFS before anything reads them */
#endif
    const sel_host* host = sel_host_default();
    const sel_tag* machine_tags = sel_machine_probe(host); /* probed once; the registry hides what it cannot run */
    const char* out_id;
    const char* ui_id = option(argc, argv, "--ui", NULL); /* NULL: the machine default (I1023), set after the registry is up */
    const char* start = option(argc, argv, "--start-dir", NULL);
    const char* catalogue = option(argc, argv, "--catalogue", NULL);
    sel_library* library = NULL;
    int a;
    int is_null;
    int clockless;
    const sel_tag* oh;
    sel_engine_config cfg;
    char cfgdir[256];
    sel_engine* e;
    sel_out_open_fn out_open;
    sel_out_close_fn out_close;
    sel_out_set_source_fn out_set_source;
    sel_out_pump_fn out_pump;
    sel_ui_open_args args;
    int input_consumed = 0; /* the --input script is consumed once per process, whichever UI replays it (I246) */
    sel_ui_art art_src;
    sel_engine_stats est;
    const sel_tag* ust;
    void* out;
    shell_output so;
    uint32_t rate;
    void* ctx[3];
    unsigned u;
    char console_err[160] = "";
    char ui_why[256] = ""; /* the reason a UI refused to open (sel_ui_open_args.why, I916) */
    const char* fallback_why = NULL; /* set when the text UI replaced a MUI that could not open (I671b) */
    int has_stats = 0;
#if !defined(__amigaos__) && !defined(AMIGA)
    char cwd[1024];
#endif
    char cmd[1100];
    uint32_t waits = 0;
    uint32_t gap_ms_max = 0; /* I1082a: longest wall time between two UI wait returns, pump included */
    int engine_thread = 0; /* I1082a: 1 once the engine pumps on its own thread (I1082f) */
    uint32_t wait_ms_min = 0xFFFFFFFFu; /* the smallest and largest UI wait the loop asked for (I684c) */
    uint32_t wait_ms_max = 0;
    int has_keys = option(argc, argv, "--keys", NULL) != NULL;
    /* Preferred media-session integration per OS; sel_registry_default_integration falls back
     * to "none" when it is not built (Amiga, Linux without libsystemd, Windows). */
#if defined(__APPLE__)
    const char* prefer_int = "nowplaying";
#elif defined(__linux__)
    const char* prefer_int = "mpris";
#else
    const char* prefer_int = "";
#endif
    const char* int_id;
    sel_int_session* isess = NULL;
    int ctl_fd = -1;
    unsigned socket_cmds = 0;
    (void)ctl_fd;
    (void)socket_cmds;
#ifndef SEL_NO_CONTROL_SOCKET
    char ctl_path[512];
#endif
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
    ctl_ctx cc;
#endif
#ifdef __amigaos__
    arexx_port* arexx = NULL;
#endif

    for (a = 1; a < argc; a++) {
        /* I1352b: --help prints the usage on stdout and exits before any UI, requester or library opens. */
        if (strcmp(argv[a], "--help") == 0 || strcmp(argv[a], "-h") == 0 || strcmp(argv[a], "-?") == 0 ||
            strcmp(argv[a], "?") == 0) {
            fputs("usage: selecta [options] [song or folder ...] [KEY=VALUE ...]\n"
                  "  --ui <id>            user interface to open (repeat for several); --view <name> start view\n"
                  "  --backend <id>       screen backend of the desktop UI; --size <WxH> its size\n"
                  "  --output <id>        audio output; --integration <id> media-session integration\n"
                  "  --db <file>          library database; --catalogue <file> read-only catalogue\n"
                  "  --config-dir <dir>   preferences drawer; --start-dir <dir> first folder shown\n"
                  "  --input <file>       replay a key script; --keys <text> send keys at start\n"
                  "  --log <file>         write start-up messages to a file; --stats print run statistics\n"
                  "  --help               show this text\n",
                  stdout);
            return 0;
        }
    }
    {
        /* --log <file>: stderr (all startup errors) goes to the file; the Amiga shell cannot redirect libnix stderr. */
        const char* log_path = option(argc, argv, "--log", "");
        if (log_path[0] != '\0' && freopen(log_path, "w", stderr) == NULL) {
            return 1;
        }
    }
    {
        int ta;
        for (ta = 1; ta < argc; ta++) {
            g_trace = g_trace || strcmp(argv[ta], "--stats") == 0;
        }
        g_phase_trace = g_trace || option(argc, argv, "--log", "")[0] != '\0';
        g_trace_t0 = host->clock_ms(host);
    }
    if (g_phase_trace) {
        sel_trace_system_time();
        fflush(stderr); /* I625a4: see sel_trace */
    }
    sel_trace(host, "main begin");
    sel_trace_load_address();
    {
        uint32_t registered = sel_registry_init_machine(host, machine_tags);
        char note[80];
        snprintf(note, sizeof note, "registry init and plugin registration done plugins=%u", (unsigned)registered);
        sel_trace(host, note);
    }
    if (ui_id == NULL) {
        /* I1023: a launch with no --ui (a double-click on Selecta.app) takes the machine default UI, and its default backend. */
        int user_launch = default_ui_allowed(argc, argv);
        const char* dflt_backend = user_launch ? sel_registry_default_backend(machine_tags) : NULL;
        static char* dflt_argv[SHELL_MAX_ARGS + 3];
        ui_id = user_launch ? sel_registry_default_ui(machine_tags) : "text";
        if (dflt_backend != NULL && option(argc, argv, "--backend", NULL) == NULL && argc <= SHELL_MAX_ARGS) {
            int k;
            for (k = 0; k < argc; k++) {
                dflt_argv[k] = argv[k];
            }
            dflt_argv[argc] = (char*)"--backend";
            dflt_argv[argc + 1] = (char*)dflt_backend;
            dflt_argv[argc + 2] = NULL;
            argv = dflt_argv;
            argc += 2;
        }
    }
    out_id = option(argc, argv, "--output", sel_registry_default_output(machine_tags));
    is_null = strcmp(out_id, "null") == 0;
    int_id = option(argc, argv, "--integration",
                    (is_null || has_keys) ? "none" : sel_registry_default_integration(prefer_int));
    oh = hooks_of(SEL_PLUGIN_KIND_OUTPUT, out_id);
    for (a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--ui") == 0 && a + 1 < argc) {
            if (g_ui_count >= SHELL_MAX_UIS) {
                STARTUP_FAIL("too many --ui");
                return 2;
            }
            if (!ui_resolve(argv[a + 1], &g_uis[g_ui_count])) {
                ui_fail(argv[a + 1]);
                return 2;
            }
            g_ui_count++;
        }
        if (strcmp(argv[a], "--stats") == 0) {
            has_stats = 1;
            g_stats = 1;
        }
    }
    if (g_ui_count == 0 && !ui_resolve(ui_id, &g_uis[g_ui_count++])) {
        ui_fail(ui_id);
        return 2;
    }
    if (oh == NULL) {
        STARTUP_FAIL("output '%s' is not registered", out_id);
        return 2;
    }
    out_open = (sel_out_open_fn)sel_tag_find(oh, SEL_OUT_OPEN, 0);
    out_close = (sel_out_close_fn)sel_tag_find(oh, SEL_OUT_CLOSE, 0);
    out_set_source = (sel_out_set_source_fn)sel_tag_find(oh, SEL_OUT_SET_SOURCE, 0);
    out_pump = (sel_out_pump_fn)sel_tag_find(oh, SEL_OUT_PUMP, 0);
    clockless = sel_tag_find(oh, SEL_OUT_CLOCKLESS, 0) != 0;
#ifdef __EMSCRIPTEN__
    clockless = 0; /* I694b: the page's null output is no test clock; a clockless pump waits up to 60 s for library reads on the browser main thread */
#endif
    ctx[0] = NULL;
    if (!out_open || !out_close || !out_set_source || !out_pump) {
        STARTUP_FAIL("a plugin lacks a hook");
        return 2;
    }

    memset(&cfg, 0, sizeof cfg);
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    cfg.registry_last_reject = sel_registry_last_reject;
    cfg.registry_hidden_text = sel_registry_hidden_text; /* I1313c: the UI shows why a player is off */
    if ((unsigned long long)sel_tag_find(machine_tags, SEL_MACHINE_FAST_RAM, 0) + (unsigned long long)sel_tag_find(machine_tags, SEL_MACHINE_CHIP_RAM, 0) <= 16ull * 1024 * 1024) {
        g_evt_ring_slots = 32u;
    }
    cfg.machine = machine_tags; /* queue and browse buffers scale with the machine */
    /* RADIO-UNDER-SOURCE-8C4F: option() reads "--db <file>" only; a silently ignored "--db=<file>" fell back to the user's DB. */
    for (a = 1; a < argc; a++) {
        if (strncmp(argv[a], "--db=", 5) == 0 || strncmp(argv[a], "--config-dir=", 13) == 0) {
            STARTUP_FAIL("write %.*s and its value as two arguments, not %s", (int)(strchr(argv[a], '=') - argv[a]), argv[a], argv[a]);
            return 2;
        }
    }
    if (catalogue != NULL) {
        library = sel_cli_open_catalogue(catalogue);
        if (library == NULL) {
            return 1;
        }
        cfg.library = library;
    } else {
        /* The persistent library (I205): --db, else the default path. A scripted or null-output run
         * never touches the user's default DB, so a test does not depend on the machine it runs on. */
        const char* db = option(argc, argv, "--db", NULL);
        char dbpath[300];
        sel_library_trace_enable(g_trace || g_phase_trace);
#ifdef __EMSCRIPTEN__
        int no_db = has_keys; /* I694b: the page has no audio output yet, so null is its default output, not a scripted run */
#else
        int no_db = has_keys || is_null;
#endif
        if (db == NULL && !no_db) {
            db = default_db_path(option(argc, argv, "--config-dir", NULL), dbpath, sizeof dbpath);
        }
        if (db != NULL) {
            library = sel_library_open(host, machine_tags, 0, db);
            if (library == NULL) {
                char mem_[160];
                STARTUP_FAIL("cannot open the library database %s (memory: %s). Check that the drawer exists and is not write protected, that the disk has free space, or give another file with --db.", db, sel_memory_state(mem_, sizeof mem_));
                return 1;
            }
            cfg.library = library;
            /* I1397: the Radios list (Modules.pl Radio first) in Your Library on every UI; a scripted run keeps its test DB as written.
             * CTFIX-D4F7: an --exec run is scripted too (a test seeding its playlists by id: the seeded Radios list took id 1, so
             * PLAYLIST_ADD_SONG 1 filled Radios instead of the test's first playlist). Not added to scripted_run, which also gates the
             * control socket and the keystore of --exec runs. */
            if (!scripted_run(argc, argv, has_keys, is_null) && option(argc, argv, "--exec", NULL) == NULL) (void)sel_library_radios_seed(library);
        }
    }
    cfg.config_dir = option(argc, argv, "--config-dir", NULL);
#ifndef SEL_NO_CONTROL_SOCKET
    /* I1470: the user's own session keeps the DEViLBOX login in the Keychain (Touch ID); test and --config-dir runs
     * keep the token file, so they never touch the user's Keychain. Before engine create: it starts the rating push. */
    sel_devilbox_use_keystore(cfg.config_dir == NULL && !scripted_run(argc, argv, has_keys, is_null));
#endif
    if (cfg.config_dir == NULL && sel_config_dir(cfgdir, sizeof cfgdir)) {
        cfg.config_dir = cfgdir;
    }
    sel_trace(host, "library open done (sel_library_open plus first queries)");
    if (library != NULL) sel_library_watch(1); /* I906a: this thread runs every UI and the engine pump; a library wait here is a debug-guard hit */
    e = sel_engine_create(host, &cfg);
    sel_trace(host, "engine created (prefs load, catalogue open, source setup)");
    /* I774o R12b: the baked UADE data ships with the install; this only updates it, never in a scripted run. */
    if (library != NULL && cfg.config_dir != NULL && !has_keys && !is_null) {
        (void)sel_library_uadedata_kick(library, cfg.config_dir);
    }
    if (e == NULL) {
        char mem_[160];
        STARTUP_FAIL("not enough memory to start the engine (%s). Memory: %s. Close other programs or free memory, then start Selecta again.",
                     sel_engine_create_failure(), sel_memory_state(mem_, sizeof mem_));
        return 1;
    }
    if (getenv("SELECTA_PUBLISH_MEASURE") != NULL) {
        (void)sel_engine_publish_enable(e, 2u); /* I1082d: copy the state every pump without serving it, so --stats shows pub_bytes_max and pub_us_max */
    }
    rate = sel_registry_output_rate(oh, machine_tags);
    sel_engine_set_mix(e, rate, SHELL_RESAMPLER);
    sel_engine_set_output(e, oh);
    out = out_open(sel_engine_plugin_host(e), rate, 2); /* I729: the plugin host answers prefs.conf keys */
    if (out == NULL) {
        STARTUP_FAIL("no audio output could be opened. Check that no other program holds the audio device (ahi.device or audio.device), that AHI is installed for the AHI output, then start again.");
        sel_engine_destroy(e);
        return 77;
    }
    g_mark_audio = !clockless;
    out_set_source(out, audio_pull, e);
    sel_engine_output_opened(e, out);
    so.rate = rate;
    so.open = out_open;
    so.close = out_close;
    so.set_source = out_set_source;
    so.pump = out_pump;
    so.machine = machine_tags;
    so.host = sel_engine_plugin_host(e);
    so.engine = e;
    so.out = out;
    so.paced = sel_tag_find(oh, SEL_OUT_UNPACED, 0) == 0;
    so.flush = (sel_out_flush_fn)sel_tag_find(oh, SEL_OUT_FLUSH, 0);
    sel_engine_set_handover(e, shell_handover, &so);
    sel_engine_set_flush(e, shell_flush, &so);
    sel_engine_set_hw_stepped(e, clockless); /* scripted time steps a handed-over song (no wall clock in a clockless run) */
    sel_engine_set_output_switch(e, shell_switch_output, &so);

    memset(&args, 0, sizeof args);
    args.engine = e;
    args.host = host;
    args.input_consumed = &input_consumed;
    args.find_plugin = sel_registry_find;
    args.output_id = out_id;
    args.argc = argc;
    args.argv = (const char* const*)argv;
    args.trace = sel_trace;
    args.why = ui_why;
    args.why_cap = sizeof ui_why;
    if (library != NULL) {
        sel_library_art_provider(library, &art_src);
        args.art = &art_src;
    }
    sel_trace(host, "output open done, UI open begin");
    for (u = 0; u < g_ui_count; u++) {
        g_uis[u].state = g_uis[u].open(&args);
        sel_trace(host, "UI open returned");
        /* Only the MUI plugin that cannot open (MUI-P1-4, Q26) has already said why (requester); the shell keeps the text UI.
         * Every other UI that refuses (bad --format, --clock, scale, no SDL) must fail the start with rc 1. */
        if (g_uis[u].state == NULL && strcmp(g_uis[u].id, "mui") == 0 && ui_resolve("text", &g_uis[u])) {
            /* The text UI needs a console; Run >NIL: and a Workbench start have none (I671b), so open one first. */
            if (sel_console_ensure(console_err, sizeof console_err)) {
                g_uis[u].state = g_uis[u].open(&args);
                if (g_uis[u].state == NULL) {
                    snprintf(console_err, sizeof console_err, "the text UI could not open either");
                }
            }
            fallback_why = console_err;
        }
        if (g_uis[u].state == NULL) {
            if (fallback_why != NULL) {
                STARTUP_FAIL("the MUI window could not open, and the text UI fallback failed: %s", fallback_why);
            } else if (ui_why[0] != '\0') {
                STARTUP_FAIL("the UI '%s' could not open: %s", g_uis[u].id, ui_why);
            } else {
                STARTUP_FAIL("the UI could not open. Start Selecta from a Shell window, or from the Workbench with MUI 3.8 installed.");
            }
            while (u-- > 0) {
                g_uis[u].close(g_uis[u].state);
            }
            if (so.out != NULL) {
                so.close(so.out);
            }
            sel_engine_destroy(e);
            return 1;
        }
    }
    ctx[0] = e;
    sel_engine_set_ui_view_styles(e, g_uis[0].view_styles);
    ctx[1] = g_uis[0].state;
    ctx[2] = NULL;

#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
    cc.engine = e;
    cc.sink_ctx = ctx;
#endif
#ifdef __amigaos__
    arexx = arexx_open(); /* after the engine exists, before the first UI turn; NULL leaves ARexx off */
    arexx_set_theme_handler(arexx_theme, NULL);
#endif
#ifndef SEL_NO_CONTROL_SOCKET
    /* I573: a scripted run (--keys, or the desktop UI's --input feeder) opens no control socket unless SELECTA_SOCKET asks.
     * With the socket open, a clockless run polls it SHELL_TURN_MS per turn, so a headless --input run plays its song in
     * real time, and whether the socket binds depends on the TMPDIR length (sun_path), which made run time path-dependent.
     * --console-frames and --output null are scripted too (I575): a test run never depends on whether the user's own
     * Selecta is running on the same socket path. */
    if (!scripted_run(argc, argv, has_keys, is_null) || getenv("SELECTA_SOCKET") != NULL) {
        sel_ctl_path(ctl_path, sizeof ctl_path);
        ctl_fd = sel_ctl_listen(ctl_path);
        if (ctl_fd == SEL_CTL_ALREADY_RUNNING) {
            /* I1162b: a second instance (the text UI beside the desktop app) runs a full UI on the same library with no
             * control socket. ctl_fd must stay negative so the serve and close paths skip it: sel_ctl_close would unlink
             * the first instance's socket file. */
            ctl_fd = -1;
            fprintf(stderr, "selecta: another instance owns %s; this one runs without remote control\n", ctl_path);
            if (g_trace) {
                fprintf(stderr, "second_instance_no_socket=1\n");
            }
        }
    }
#endif
    if (strcmp(int_id, "none") != 0) {
        isess = sel_int_session_open(e, int_id, sink, ctx);
        sel_int_session_set_art(isess, library != NULL ? &art_src : NULL);
        if (isess == NULL) {
            STARTUP_FAIL("integration '%s' is not available", int_id);
        }
        ctx[2] = isess;
    }

    if (start == NULL) {
#if defined(__amigaos__) || defined(AMIGA)
        start = "PROGDIR:";
#else
        start = getcwd(cwd, sizeof cwd);
#endif
    }
    if (start != NULL && sel_path_is_absolute(start)) {
        snprintf(cmd, sizeof cmd, "LIBRARY_BROWSE %s", start);
        send_line(e, ctx, cmd);
        const char* view = option(argc, argv, "--view", "");
        int own = strcmp(ui_id, "desktop") == 0 && (view[0] == '\0' || strcmp(view, "home") == 0 || strcmp(view, "library") == 0 || strcmp(view, "folders") == 0 || /* no --view: the desktop UI starts on Home (I594) */
                                                     strcmp(view, "playlists") == 0 || strcmp(view, "songs") == 0);
        /* the desktop UI enters these pages itself (desk_page_goto), the one place their engine verbs live (I266) */
        if (!own) {
            if (strcmp(option(argc, argv, "--view", ""), "home") == 0) { /* the start view the user named: Home, not the folder list */
                send_line(e, ctx, "VIEW_SOURCE home");
                send_line(e, ctx, "VIEW_WINDOW 32");
                sel_engine_pump(e, sink, ctx);
            } else if (strcmp(option(argc, argv, "--view", ""), "library") == 0) { /* the Library page: composers and the stats (DUI-P4-3) */
                send_line(e, ctx, "VIEW_SHOW browse");
                send_line(e, ctx, "COMPOSERS_SHOW");
                send_line(e, ctx, "STATS_SHOW");
            } else if (strcmp(option(argc, argv, "--view", ""), "playlists") == 0 || strcmp(option(argc, argv, "--view", ""), "songs") == 0) {
                send_line(e, ctx, "VIEW_SOURCE folders"); /* the saved playlists: the Playlists page lists them, the Songs page drops onto them */
                send_line(e, ctx, "VIEW_WINDOW 64");
            } else {
                send_line(e, ctx, "VIEW_SHOW browse");
            }
        }
    }
    apply_option_words(e, ctx, argc, argv);
    {
        /* I427f: a built-in module the loader could not load is an error the UI shows (toast path); reported here, after the startup send_line pumps (ctlexec drops events), so the first sink pump delivers it, never a silent gap */
        const sel_registry_stats* rs = sel_registry_get_stats();
        uint32_t mi;
        for (mi = 0; mi < rs->builtin_missing; mi++) {
            const char* mname = sel_registry_builtin_missing_name(mi);
            if (mname != NULL) {
                sel_engine_report_error(e, "plugin_module_missing", mname);
            }
        }
    }
    {
        /* I899g: Amiga without AmiSSL skips https mirrors; the one-line install note goes through the same toast path */
        const char* tls_note = sel_tls_missing_note();
        if (tls_note != NULL) {
            sel_engine_report_error(e, "tls_unavailable", tls_note);
        }
    }
    sel_trace(host, "all UIs open, first pump begin");
    pump_turn(e, clockless, sink, ctx);
    sel_trace(host, "first pump done (start-up source sync turn)");
    for (a = 1; a < argc; a++) { /* `selecta <share link>` opens the song, playlist or view the link names (I180) */
        if (sel_share_is_link(argv[a])) {
            char pool[1536];
            snprintf(cmd, sizeof cmd, "OPEN %s", argv[a]);
            if (sel_engine_send_line(e, cmd, pool, sizeof pool) == SEL_CODEC_OK) {
                sel_engine_pump(e, sink, ctx);
            }
        }
    }
    for (a = 1; a < argc; a++) { /* the song named on the command line is opened and played, whatever the UI (I674) */
        if (is_song_argument(argc, argv, a)) {
            char pool[1536];
            snprintf(cmd, sizeof cmd, "OPEN %s", argv[a]);
            if (sel_engine_send_line(e, cmd, pool, sizeof pool) == SEL_CODEC_OK) {
                sel_engine_pump(e, sink, ctx);
                send_line(e, ctx, "PLAY");
            }
            break;
        }
    }
    for (a = 1; a + 1 < argc; a++) {
        if (strcmp(argv[a], "--exec") == 0) {
            char pool[1024];
            if (strncmp(argv[a + 1], "UI_SWITCH ", 10) == 0) { /* the shell owns the UIs, not the engine */
                if (ui_switch(argv[a + 1] + 10, &args, ctx) < 0) {
                    #ifdef __amigaos__
                    arexx_shutdown(arexx, &cc);
                    #endif
                    return 1;
                }
            } else if (sel_engine_send_line(e, argv[a + 1], pool, sizeof pool) == SEL_CODEC_OK) {
                (void)sel_engine_pump_reads(e, sink, ctx, 60000u); /* I829: a --exec line is a script step: its posted read lands first */
                sel_trace(host, "sel_engine_scan_wait begin");
                sel_engine_scan_wait(e, sink, ctx); /* a --exec LIBRARY_SCAN finishes before the next option (I336) */
                sel_trace(host, "sel_engine_scan_wait done");
            }
        }
    }

    /* A clockless output (null, wav): each turn pumps exactly one UI_WAIT's worth
     * of frames, so a run is deterministic. A real output paces the loop. */
    {
        shell_loop L;
        memset(&L, 0, sizeof L);
        L.e = e;
        L.clockless = clockless;
        L.so = &so;
        L.args = &args;
        L.ctx = ctx;
        L.isess = isess;
        L.ctl_fd = ctl_fd;
#if !defined(SEL_NO_CONTROL_SOCKET) || defined(__amigaos__)
        L.cc = &cc;
#endif
#ifdef __amigaos__
        L.arexx = arexx;
#endif
        L.host = host;
        L.wait_ms_min = wait_ms_min;
        L.wait_ms_max = wait_ms_max;
#ifdef __EMSCRIPTEN__
        emscripten_set_main_loop_arg(shell_web_turn, &L, 0, 1); /* never returns: the page is the process */
#else
        for (;;) {
            int tr = shell_turn(&L);
            if (tr == 2) {
                return 1;
            }
            if (tr == 1) {
                break;
            }
        }
#endif
        waits = L.waits;
        socket_cmds = L.socket_cmds;
        gap_ms_max = L.gap_ms_max;
        wait_ms_min = L.wait_ms_min;
        wait_ms_max = L.wait_ms_max;
    }

    ust = ui_stats_of(&g_uis[0]);
    sel_engine_stats_get(e, &est);
    printf("rating_pending=%u\n", (unsigned)est.rating_pending); /* I958: served from the writer's counter, never a library request */
    printf("lib_writes_done=%u\n", (unsigned)est.lib_writes_done); /* I906f: queued library writes that ran */
    printf("skip_excluded=%u\n", (unsigned)est.skip_excluded); /* I906g: skip-flagged rows the random order left out */
    printf("radio_appends=%u\n", (unsigned)est.radio_appends); /* I906g: songs the posted radio draw appended */
    printf("shell_wait_ms_min=%u shell_wait_ms_max=%u\n", (unsigned)(wait_ms_min == 0xFFFFFFFFu ? 0u : wait_ms_min), (unsigned)wait_ms_max); /* what the shell asked the UI to wait (I684c) */
    printf("ui_gap_ms_max=%u engine_thread=%d engine_pumps=%u evt_ring_events=%u\n", (unsigned)gap_ms_max, engine_thread, (unsigned)g_engine_pumps, (unsigned)g_evt_ring_events); /* I1082a, I1082c */
    {
        uint32_t pub_n, pub_bytes, pub_us;
        sel_engine_publish_stats(e, &pub_n, &pub_bytes, &pub_us);
        printf("publishes=%u pub_bytes_max=%u pub_us_max=%u\n", (unsigned)pub_n, (unsigned)pub_bytes, (unsigned)pub_us); /* I1082d */
    }
    printf("ui_waits=%u flushes=%u keys=%u\n", (unsigned)waits, (unsigned)sel_tag_find(ust, SEL_UI_STAT_FLUSHES, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_KEYS, 0));
    printf("hw_handovers=%u hw_starts=%u replayer=%s\n", (unsigned)est.hw_handovers, (unsigned)est.hw_starts,
           est.replayer != NULL ? est.replayer : "none");
    printf("module_loads=%u\n", (unsigned)sel_registry_get_stats()->module_loads); /* I427e4: Amiga LoadSeg player loads */
    printf("sysfile missing_reports=%u fetches=%u installed=%u reopens=%u state=%u\n", (unsigned)est.sysfile_missing_reports,
           (unsigned)est.sysfile_fetches, (unsigned)est.sysfile_installed, (unsigned)est.sysfile_reopens, (unsigned)est.sysfile_state); /* I710ga4 sentinels */
    printf("songs_opened=%u queue_version=%u\n", (unsigned)est.songs_opened,
           (unsigned)sel_engine_state(e)->queue_version);
    if (has_stats) { /* I427b: what the open song's replayer rendered and what reached the output (null output: the peak sample) */
        sel_out_stats_fn ostats = (sel_out_stats_fn)sel_tag_find(oh, SEL_OUT_STATS, 0);
        const sel_tag* os = ostats != NULL && so.out != NULL ? ostats(so.out) : NULL;

        printf("replayer_render_calls=%u rendered_frames=%u out_peak=%u out_av_buffers=%u out_av_flushes=%u\n",
               (unsigned)est.replayer_render_calls, (unsigned)est.rendered_frames,
               os != NULL ? (unsigned)sel_tag_find(os, SEL_OUT_STAT_PEAK, 0) : 0u,
               os != NULL ? (unsigned)sel_tag_find(os, SEL_OUT_STAT_AV_BUFFERS, 0) : 0u,
               os != NULL ? (unsigned)sel_tag_find(os, SEL_OUT_STAT_AV_FLUSHES, 0) : 0u);
    }
    if (has_stats && est.replayer != NULL) { /* I427d: where the open song's replayer module was loaded from */
        uint32_t ri;

        for (ri = 0; ri < sel_registry_count(); ri++) {
            const char* rid = (const char*)sel_tag_find(sel_registry_get(ri), SEL_PLUGIN_ID, 0);

            if (rid != NULL && strcmp(rid, est.replayer) == 0) {
                printf("replayer_origin=%s\n", sel_registry_origin(ri));
                break;
            }
        }
    }
    if (has_stats) { /* the song the engine has open, for the mouse test (DUI-P3-2) */
        printf("song=%s\n", sel_engine_state(e)->song.path != NULL ? sel_engine_state(e)->song.path : "");
    }
    printf("collection_orders=%u\n", (unsigned)est.collection_orders); /* I994d1: song list pages whose order the engine built */
    printf("links_parsed=%u links_made=%u\n", (unsigned)est.links_parsed, (unsigned)est.links_made);
    printf("sources_listed=%u evt_dropped=%u sources_rows=%u\n", (unsigned)est.sources_listed, (unsigned)est.evt_dropped, (unsigned)est.sources_rows);

    printf("cmdline_runs=%u palette_opens=%u bindings=%u playlist_entries=%u undo_depth=%u redo_depth=%u view_style=%s\n",
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_CMDLINE_RUNS, 0), (unsigned)sel_tag_find(ust, SEL_UI_STAT_PALETTE_OPENS, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_BINDINGS, 0), (unsigned)sel_engine_state(e)->queue_count,
           (unsigned)est.undo_depth, (unsigned)est.redo_depth, sel_view_style_label(sel_engine_state(e)->view->style));

    printf("options random=%s repeat=%s queue_count=%u\n", sel_engine_state(e)->options[SEL_OPT_RANDOM], sel_engine_state(e)->options[SEL_OPT_REPEAT],
           (unsigned)sel_engine_state(e)->queue_count); /* I1184: what the option keys left */
    printf("text_table_actions=%u log=%s\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_TABLE_ACTIONS, 0), (const char*)sel_tag_find(ust, SEL_UI_STAT_TABLE_ACTION_LOG, (uintptr_t)""));
    printf("text_layout=%u layout_sets=%u sid_frames=%u\n", (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LAYOUT, 0) & 0xFFu),
           (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LAYOUT, 0) >> 8), (unsigned)sel_tag_find(ust, SEL_UI_STAT_SID_FRAMES, 0));
    printf("text_libmode=%u text_scope=%u mode_keys=%u scope_keys=%u\n", (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LIBMODE, 0) >> 4 & 0xFu),
           (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LIBMODE, 0) & 0xFu), (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LIBMODE, 0) >> 8 & 0xFFu),
           (unsigned)(sel_tag_find(ust, SEL_UI_STAT_LIBMODE, 0) >> 16 & 0xFFu));
    printf("text_menu opens=%u picks=%u answers=%u log=%s\n", (unsigned)(sel_tag_find(ust, SEL_UI_STAT_MENU, 0) & 0xFFu),
           (unsigned)(sel_tag_find(ust, SEL_UI_STAT_MENU, 0) >> 8 & 0xFFu), (unsigned)(sel_tag_find(ust, SEL_UI_STAT_MENU, 0) >> 16 & 0xFFu),
           (const char*)sel_tag_find(ust, SEL_UI_STAT_MENU_LOG, (uintptr_t)""));
    printf("text_style=%u style_draws=%u\n", (unsigned)(sel_tag_find(ust, SEL_UI_STAT_STYLE, 0) & 0xFFu),
           (unsigned)(sel_tag_find(ust, SEL_UI_STAT_STYLE, 0) >> 8));
    {
        const sel_host* ph = sel_engine_plugin_host(e);
        uintptr_t pgs = sel_tag_find(ust, SEL_UI_STAT_PAGES, 0);
        printf("text_pages shelf_opens=%u collection_opens=%u page_rows=%u page=%u\n", (unsigned)(pgs & 0xFFu),
               (unsigned)((pgs >> 8) & 0xFFu), (unsigned)((pgs >> 16) & 0xFFu), (unsigned)((pgs >> 24) & 0xFu));
        uintptr_t st = sel_tag_find(ust, SEL_UI_STAT_SETTINGS, 0);
        printf("text_settings_sets=%u settings_opens=%u settings_row=%u crossfeed=%s stereo_width=%s support_sends=%u\n", (unsigned)(st & 0xFFu),
               (unsigned)(st >> 8 & 0xFFu), (unsigned)(st >> 16 & 0xFFu), ph != NULL ? ph->config_get(ph, "dsp.crossfeed", "") : "",
               ph != NULL ? ph->config_get(ph, "mix.stereo_width", "") : "", (unsigned)(st >> 24 & 0xFFu));
    }
    printf("seek_path=%u volume=%d view_cursor=%u\n", (unsigned)est.seek_path, (int)sel_engine_state(e)->volume,
           (unsigned)sel_engine_state(e)->view->cursor);
    printf("view_window=%u\n", (unsigned)sel_engine_state(e)->view->window_rows);
    printf("view_source=%s view_style=%s cursor_key=%s\n", sel_view_source_label(sel_engine_state(e)->view->source),
           sel_view_style_label(sel_engine_state(e)->view->style),
           sel_engine_view_cursor_key(e) != NULL ? sel_engine_view_cursor_key(e) : "");
    printf("view_rows=%u\n", (unsigned)sel_engine_state(e)->view->row_count); /* I473: how many rows the view lists */

    printf("viz_frames=%u scope_reads=%u pattern_rows=%u mutes=%u dsp=crossfeed:%s fades=%u sleep_armed=%u\n",
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_VIZ_FRAMES, 0), (unsigned)sel_tag_find(ust, SEL_UI_STAT_SCOPE_READS, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_PATTERN_ROWS, 0), (unsigned)est.mutes,
           est.crossfeed_on ? "on" : "off", (unsigned)est.fades, (unsigned)est.sleep_armed);

    printf("ui_frames=%u ui_hash=%08x\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_FRAMES, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_HASH, 0));

    if (has_stats) { /* one line per open UI (DUI-P1-4) */
        for (u = 0; u < g_ui_count; u++) {
            const sel_tag* us = ui_stats_of(&g_uis[u]);
            printf("ui_open_mui=%u\n", (unsigned)sel_tag_find(us, SEL_UI_STAT_OPEN_MUI, 0)); /* MUI-P1-5 sentinel */
            printf("ui_stats id=%s frames=%u widget_draws=%u uim_updates=%u uim_dirty=%u uim_layout=%u tweens=%u effect_prims=%u dirty_pixels=%u dirty_total=%u canvas_hash=%s draw_prims=%u missing_glyphs=%u glyphs=%u view_opens=%u art_decodes=%u art_tile_hash=%s present_hash=%s upload_pixels=%u presents=%u scale=%u atlas_rebuilds=%u icon_rebuilds=%u atlas_builds=%u actions_fired=%u actions_distinct=%u focus_moves=%u searches=%u arrows=%u focus=%u hovers=%u clicks=%u double_clicks=%u drags=%u sorts=%u sort_dir=%u top_row=%u menus=%u row_plays=%u tooltips=%u gestures=%u tile_size=%u scroll_px=%u open_tile=%u transport_hits=%u play_state=%u repeat_mode=%u random_on=%u subsong=%u frame_parts=%u home_parts=%u tile_cards=%u palette_colours_ui=%u palette_colours_art=%u palette_colours_tile=%u palette_colours_panel=%u palette_colours_flow=%u quant_calls=%u art_ms_max=%u turn_ms_max=%u frame_ms_min=%u frame_ms_avg=%u frame_ms_max=%u page_dirty_pixels=%u paint_ms_min=%u paint_ms_avg=%u paint_ms_max=%u present_ms_min=%u present_ms_avg=%u present_ms_max=%u atlas_ms=%u atlas_baked_hits=%u icon_resampled=%u ui_scale_q16=%u ui_zoom=%s ui_logical=%ux%u shelf_album_art_draws=%u tooltip_targets=%u bitmap_hits_mini4=%u bitmap_hits_mini6=%u bitmap_hits_mini8=%u headline_hits_18=%u headline_hits_24=%u view_cursor_repaints=%u search_skips=%u viz_tip_up=%u viz_tip_drawn=%u viz_falloff_runs=%u search_scroll=%u search_follows=%u focus_route_main=%u focus_route_player=%u focus_route_sidebar=%u focus_route_detail=%u side_cursor=%u side_cursor_draws=%u page=%u\n", g_uis[u].id,
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_FRAMES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_WIDGET_DRAWS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_UIM_UPDATES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_UIM_DIRTY, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_UIM_LAYOUT, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TWEENS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_EFFECT_PRIMS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_DIRTY_PIXELS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_DIRTY_TOTAL, 0),
                   stat_hash_str(us, SEL_UI_STAT_CANVAS_HASH),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_DRAW_PRIMS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_MISSING_GLYPHS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_GLYPHS_DRAWN, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_VIEW_OPENS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ART_DECODES, 0),
                   stat_hash_str(us, SEL_UI_STAT_ART_TILE_HASH),
                   stat_hash_str(us, SEL_UI_STAT_PRESENT_HASH),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_UPLOAD_PIXELS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PRESENTS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SCALE, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_ATLAS_REBUILDS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ICON_REBUILDS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_ATLAS_BUILDS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ACTIONS_FIRED, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ACTIONS_DISTINCT, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS_MOVES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SEARCHES, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ARROWS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_HOVERS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_CLICKS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_DOUBLE_CLICKS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_DRAGS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SORTS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SORT_DIR, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_TOP_ROW, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_MENUS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ROW_PLAYS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TOOLTIPS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_GESTURES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TILE_SIZE, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SCROLL_PX, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_OPEN_TILE, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_TRANSPORT_HITS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_PLAY_STATE, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_REPEAT_MODE, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_RANDOM_ON, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SUBSONG, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FRAME_PARTS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_HOME_PARTS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TILE_CARDS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PALETTE_COLOURS_UI, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PALETTE_COLOURS_ART, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PALETTE_COLOURS_TILE, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PALETTE_COLOURS_PANEL, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PALETTE_COLOURS_FLOW, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_QUANT_CALLS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_ART_MS_MAX, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_TURN_MS_MAX, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_FRAME_MS_MIN, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FRAME_MS_AVG, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_FRAME_MS_MAX, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_PAGE_DIRTY, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PAINT_MS_MIN, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_PAINT_MS_AVG, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PAINT_MS_MAX, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_PRESENT_MS_MIN, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_PRESENT_MS_AVG, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_PRESENT_MS_MAX, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ATLAS_MS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_ATLAS_BAKED_HITS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_ICON_RESAMPLED, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SCALE_Q16, 65536u), (const char*)sel_tag_find(us, SEL_UI_STAT_ZOOM, (uintptr_t) "100"),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_LOGICAL_W, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_LOGICAL_H, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SHELF_ALBUM_ART_DRAWS, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TOOLTIP_TARGETS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_BITMAP_HITS_MINI4, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_BITMAP_HITS_MINI6, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_BITMAP_HITS_MINI8, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_HEADLINE_HITS_18, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_HEADLINE_HITS_24, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_VIEW_CURSOR_REPAINTS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SEARCH_SKIPS, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_VIZ_TIP_UP, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_VIZ_TIP_DRAWN, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_VIZ_FALLOFF_RUNS, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_SEARCH_SCROLL, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SEARCH_FOLLOWS, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS_ROUTE_MAIN, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS_ROUTE_PLAYER, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS_ROUTE_SIDEBAR, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FOCUS_ROUTE_DETAIL, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_SIDE_CURSOR, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SIDE_CURSOR_DRAWS, 0),
                    (unsigned)sel_tag_find(us, SEL_UI_STAT_PAGE, 0));
            printf("ui_stats_pump id=%s pump_ms_max=%u lib_ui_guard_hits=%u lib_ui_allowed_waits=%u lib_ui_watched_waits=%u lib_ui_wait_ms=%u\n", g_uis[u].id,
                   (unsigned)g_pump_ms_max, (unsigned)sel_library_ui_guard_hits(), (unsigned)sel_library_allowed_waits(),
                   (unsigned)sel_library_watched_waits(), (unsigned)sel_library_watched_wait_ms());
            { /* I961: per call site (tag, request id) of those watched waits */
                const char* site;
                uint32_t si, sreq, scalls, sms;
                for (si = 0; sel_library_site_stat(si, &site, &sreq, &scalls, &sms); si++) {
                    printf("ui_lib_site id=%s site=%s req=%u calls=%u ms=%u\n", g_uis[u].id, site, (unsigned)sreq, (unsigned)scalls, (unsigned)sms);
                }
            }
            {
                static const char* const pcls[] = {"fill", "scrim", "round", "gradient", "line", "text", "mask", "image", "shadow", "icon", "genart", "dirty", "clip", "palette", "quant", "art"};
                static const char* const ppt[] = {"canvas", "song", "sidebar", "main", "transport", "progress", "volume", "status", "focus", "tip", "overlay", "visual"};
                size_t k;
                printf("ui_paint id=%s span_px=%u readbacks=%u", g_uis[u].id, (unsigned)sel_tag_find(us, SEL_UI_STAT_SPAN_PIXELS, 0),
                       (unsigned)sel_tag_find(us, SEL_UI_STAT_READBACKS, 0));
                for (k = 0; k < sizeof pcls / sizeof pcls[0]; k++) {
                    printf(" paint_ms_%s=%u paint_n_%s=%u", pcls[k], (unsigned)sel_tag_find(us, SEL_UI_STAT_PROF_MS_FILL + (uint32_t)k, 0),
                           pcls[k], (unsigned)sel_tag_find(us, SEL_UI_STAT_PROF_N_FILL + (uint32_t)k, 0));
                }
                for (k = 0; k < sizeof ppt / sizeof ppt[0]; k++) {
                    printf(" painter_ms_%s=%u", ppt[k], (unsigned)sel_tag_find(us, SEL_UI_STAT_PT_MS_CANVAS + (uint32_t)k, 0));
                }
                printf("\n");
                printf("ui_flow id=%s", g_uis[u].id);
                printf(" rest_n=%u rest_paint_ms=%u rest_max_ms=%u slide_n=%u slide_paint_ms=%u slide_max_ms=%u",
                       (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_N_REST, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_PAINT_REST, 0),
                       (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_MAX_REST, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_N_SLIDE, 0),
                       (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_PAINT_SLIDE, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_MAX_SLIDE, 0));
                for (k = 0; k < sizeof pcls / sizeof pcls[0]; k++) {
                    printf(" rest_%s=%u slide_%s=%u", pcls[k], (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_MS_REST + (uint32_t)k, 0), pcls[k],
                           (unsigned)sel_tag_find(us, SEL_UI_STAT_FLOW_MS_SLIDE + (uint32_t)k, 0));
                }
                printf("\n");
            }
            printf("ui_library id=%s\n%s", g_uis[u].id, (const char*)sel_tag_find(us, SEL_UI_STAT_LIBRARY_DUMP, (uintptr_t) ""));
            printf("ui_ctl lines=%u states=%u frames=%u\n", (unsigned)sel_tag_find(us, SEL_UI_STAT_CTL_LINES, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_CTL_STATES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_CTL_FRAMES, 0));
            printf("ui_drop id=%s drops=%u scans=%u\n", g_uis[u].id, (unsigned)sel_tag_find(us, SEL_UI_STAT_DROPS, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SCANS, 0));
            printf("ui_list id=%s %s\n", g_uis[u].id, (const char*)sel_tag_find(us, SEL_UI_STAT_LIST_VIEW, (uintptr_t) ""));
            printf("ui_p4 id=%s %s\n", g_uis[u].id, (const char*)sel_tag_find(us, SEL_UI_STAT_MUI_P4, (uintptr_t) ""));
            printf("ui_backend id=%s backend=%s depth=%u\n", g_uis[u].id,
                   (const char*)sel_tag_find(us, SEL_UI_STAT_BACKEND, (uintptr_t)""),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_SCREEN_DEPTH, 0));
            printf("ui_tooltip id=%s text=%s\n", g_uis[u].id, (const char*)sel_tag_find(us, SEL_UI_STAT_TOOLTIP_TEXT, (uintptr_t) ""));
            printf("ui_home id=%s shelves=%u shelf_scroll=%u scroll_y=%u tile_queued=%u empty=%u\n%s", g_uis[u].id,
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_HOME_SHELVES, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_SHELF_SCROLL, 0),
                   (unsigned)sel_tag_find(us, SEL_UI_STAT_HOME_SCROLL_Y, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_TILE_QUEUED, 0), (unsigned)sel_tag_find(us, SEL_UI_STAT_HOME_EMPTY, 0), (const char*)sel_tag_find(us, SEL_UI_STAT_HOME_DUMP, (uintptr_t) ""));
        }
    }

    printf("viz_marks dot_rows=%u phase_points=%u\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_DOT_ROWS, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_PHASE_POINTS, 0));

    printf("library_screen opens=%u searches=%u\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_LIBRARY_OPENS, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_LIBRARY_SEARCHES, 0));
    printf("folders_screen opens=%u rows_built=%u lists_syncs=%u\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_FOLDER_OPENS, 0),
           (unsigned)est.folder_view_rows, (unsigned)est.lists_syncs);
    printf("home_view home_rows=%u home_item_shelves=%u\n", (unsigned)est.home_rows, (unsigned)est.home_item_shelves);
    printf("stats_screen stats_queries=%u\n", (unsigned)est.stats_queries);
    printf("splash_frames=%u\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_SPLASH_FRAMES, 0));
    printf("meta_panel panel_loads=%u meta_panel_rows=%u panel_clears=%u\n", (unsigned)est.panel_loads,
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_META_PANEL_ROWS, 0), (unsigned)est.panel_clears);
    printf("text_pages songinfo_actions=%u nowplay_draws=%u\n", (unsigned)sel_tag_find(ust, SEL_UI_STAT_SONGINFO_ACTIONS, 0),
           (unsigned)sel_tag_find(ust, SEL_UI_STAT_NOWPLAY_DRAWS, 0));
    printf("view_reads panel_reads=%u art_reads=%u total_reads=%u text_reads=%u group_reads=%u\n", (unsigned)est.panel_reads, (unsigned)est.art_reads, (unsigned)est.total_reads, (unsigned)est.text_reads, (unsigned)est.group_reads); /* I906d, I936 sentinels */

    printf("play_reads play_meta_reads=%u vote_reads=%u\n", (unsigned)est.play_meta_reads, (unsigned)est.vote_reads); /* I906g sentinel */
    printf("open_phases open_fetch_reads=%u open_fetch_ms_max=%u open_rp_ms_max=%u open_prepare_ms_max=%u\n",
           (unsigned)est.open_fetch_reads, (unsigned)est.open_fetch_ms_max, (unsigned)est.open_rp_ms_max,
           (unsigned)est.open_prepare_ms_max); /* I1225 */
    printf("engine_state pitch_cents=%d tempo_percent=%d mute_mask=%u mutes=%u\n", (int)sel_engine_state(e)->pitch_cents,
           (int)sel_engine_state(e)->tempo_percent, (unsigned)sel_engine_state(e)->mute_mask, (unsigned)est.mutes);
    printf("song_note bank_missing=%u\n", (unsigned)sel_engine_state(e)->song.bank_missing); /* I1127c sentinel */

#ifdef __amigaos__
    {
        char line[128];
        static const arexx_counters none = {0, 0};
        arexx_stats_line(line, sizeof line, arexx != NULL ? arexx_name(arexx) : NULL,
                         arexx != NULL ? arexx_stats(arexx) : &none);
        printf("%s\n", line);
        arexx_shutdown(arexx, &cc);
    }
#endif
#ifndef SEL_NO_CONTROL_SOCKET
    if (ctl_fd >= 0) {
        printf("socket_cmds=%u\n", socket_cmds);
        sel_ctl_close(ctl_fd, ctl_path);
    }
#endif
    sel_int_session_close(isess);
#ifndef __EMSCRIPTEN__
    sel_jam_host_close(&g_jam_host);
#endif
    for (u = 0; u < g_ui_count; u++) {
        g_uis[u].close(g_uis[u].state);
    }
    if (so.out != NULL) {
        so.close(so.out);
    }
    sel_engine_destroy(e);
    if (g_trace) {
        printf("engine_quit queue_dropped=%u\n", (unsigned)sel_engine_quit_queue_dropped()); /* I1019c */
    }
    if (library != NULL) {
        sel_library_cache_report(library); /* cache_hits= fetches= ... after LIBRARY_FETCH (I166a) */
        sel_library_close(library);
    }
    return 0;
}
