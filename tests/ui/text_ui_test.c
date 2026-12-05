/* text-ui-keys-wait (T19 companion): the text UI plugin's keys-file mode (plan M1.1 phase 5,
 * row I60 fix). A `wait <ms>` line must end after that much shell time under
 * both shell pacings: a clockless output (the shell passes the turn length
 * as UI_WAIT's timeout, the run stays deterministic) and a device-clocked
 * output (the shell passes 0 and the device paces the turn).
 * Usage: text_ui_test <scratch dir> */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/registry.h>
#include <selecta/ui.h>

#include "jam.h"
#include "jam_qr.h" /* I1544g: the join QR the Jam panel must draw */

#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(cond, ...)                                \
    do {                                                \
        if (!(cond)) {                                  \
            failures++;                                 \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

#define WAIT_MS 300u
#define TURN_MS 20u

/* Decodes one dump line (UTF-8 up to '\n') into one code point per column. Returns the column count. */
static uint32_t dump_line_cps(const char* s, uint32_t* cp, uint32_t max) {
    const unsigned char* p = (const unsigned char*)s;
    uint32_t n = 0;
    while (*p != '\0' && *p != '\n' && n < max) {
        if (*p < 0x80u) {
            cp[n++] = *p++;
        } else if ((*p & 0xE0u) == 0xC0u && p[1] != '\0') {
            cp[n++] = ((uint32_t)(p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            p += 2;
        } else if ((*p & 0xF0u) == 0xE0u && p[1] != '\0' && p[2] != '\0') {
            cp[n++] = ((uint32_t)(p[0] & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            p += 3;
        } else {
            cp[n++] = '?';
            p++;
        }
    }
    return n;
}

/* I1544g: 1 when the dump holds the QR of `url` in half blocks, module for module as sel_jam_qr encodes it. The first
 * line with a block glyph holds modules rows 0 and 1; its first block column is module column 0 (finder corner, dark). */
static int dump_has_qr(const char* dump, const char* url, int* side) {
    static unsigned char qr[SEL_JAM_QR_BUFFER];
    uint32_t cps[512], cols, c, c0 = 0;
    const char* line = dump;
    int n = sel_jam_qr(url, qr), found = 0, j, x;
    *side = n;
    while (n > 0 && *line != '\0' && !found) {
        cols = dump_line_cps(line, cps, 512u);
        for (c = 0; c < cols && !found; c++) {
            found = cps[c] == 0x2580u || cps[c] == 0x2584u || cps[c] == 0x2588u;
            c0 = c;
        }
        if (!found) {
            line = strchr(line, '\n');
            line = line != NULL ? line + 1 : "";
        }
    }
    if (!found) {
        return 0;
    }
    for (j = 0; j < (n + 1) / 2; j++) {
        cols = dump_line_cps(line, cps, 512u);
        for (x = 0; x < n; x++) {
            int t = sel_jam_qr_dark(qr, x, 2 * j), b = 2 * j + 1 < n && sel_jam_qr_dark(qr, x, 2 * j + 1);
            uint32_t want = t && b ? 0x2588u : t ? 0x2580u : b ? 0x2584u : ' ';
            if (c0 + (uint32_t)x >= cols ? want != ' ' : cps[c0 + (uint32_t)x] != want) {
                return 0;
            }
        }
        line = strchr(line, '\n');
        if (line == NULL) {
            return 0;
        }
        line++;
    }
    return 1;
}

/* 8c4f: 1 when the Jam panel's Link value, joined over its wrapped rows (same column, blank before it),
 * is exactly `url`: no token character cut at the panel edge. */
static int dump_has_link(const char* dump, const char* url) {
    uint32_t cps[512], cols, c, col = 0;
    char got[256];
    size_t n = 0;
    const char* line = strstr(dump, "Link  ");
    while (line != NULL && line > dump && line[-1] != '\n') {
        line--;
    }
    if (line == NULL) {
        return 0;
    }
    cols = dump_line_cps(line, cps, 512u);
    while (col + 5u < cols && !(cps[col] == 'L' && cps[col + 1u] == 'i' && cps[col + 2u] == 'n' && cps[col + 3u] == 'k' &&
                                cps[col + 4u] == ' ' && cps[col + 5u] == ' ')) {
        col++;
    }
    col += 6u;
    while (line != NULL && *line != '\0') {
        cols = dump_line_cps(line, cps, 512u);
        if (col >= cols || cps[col] == ' ' || cps[col - 1u] != ' ') { /* "1 guest" ends on the value column */
            break;
        }
        for (c = col; c < cols && cps[c] != ' ' && n + 1u < sizeof got; c++) {
            got[n++] = (char)cps[c];
        }
        line = strchr(line, '\n');
        line = line != NULL ? line + 1 : NULL;
    }
    got[n] = '\0';
    return strcmp(got, url) == 0;
}

typedef struct ui_hooks {
    sel_ui_open_fn open;
    sel_ui_wait_fn wait;
    sel_ui_close_fn close;
} ui_hooks;

static const char* dump_path; /* --screen-dump target, "" when the run needs no dump */
static const char* size_arg;  /* --size WxH for the next open_ui, NULL: the default grid */

static void* open_ui(const sel_host* host, sel_engine* e, const ui_hooks* h, const char* keys) {
    static const char* argv[8];
    sel_ui_open_args a;
    argv[0] = "text_ui_test";
    argv[1] = "--keys";
    argv[2] = keys;
    argv[3] = NULL;
    if (dump_path != NULL) {
        argv[3] = "--screen-dump";
        argv[4] = dump_path;
        argv[5] = NULL;
    }
    if (size_arg != NULL) {
        uint32_t k = dump_path != NULL ? 5u : 3u;
        argv[k] = "--size";
        argv[k + 1u] = size_arg;
        argv[k + 2u] = NULL;
    }
    memset(&a, 0, sizeof a);
    a.engine = e;
    a.host = host;
    a.argc = (dump_path != NULL ? 5 : 3) + (size_arg != NULL ? 2 : 0);
    a.argv = argv;
    return h->open(&a);
}

/* Runs the UI until it quits; returns the number of UI_WAIT calls, or 0 when
 * it had not quit after `cap_ms` of wall time. Each turn with timeout 0
 * sleeps one shell turn, as a device-clocked out_pump does. */
static uint32_t run(const sel_host* host, sel_engine* e, const ui_hooks* h, void* ui, uint32_t timeout,
                    uint32_t cap_ms, uint32_t* elapsed_ms) {
    struct timespec turn = {0, (long)TURN_MS * 1000000L};
    uint32_t start = host->clock_ms(host);
    uint32_t calls = 0;
    for (;;) {
        int r = h->wait(ui, timeout);
        calls++;
        sel_engine_pump(e, NULL, NULL);
        *elapsed_ms = host->clock_ms(host) - start;
        if (r < 0) {
            return calls;
        }
        if (*elapsed_ms > cap_ms) {
            return 0;
        }
        if (timeout == 0) {
            nanosleep(&turn, NULL);
        }
    }
}

/* Reads the last screen dump (24 rows) into buf; returns the byte count. */
static size_t read_dump(char* buf, size_t cap) {
    FILE* f = fopen(dump_path, "rb");
    size_t n = 0;
    if (f != NULL) {
        n = fread(buf, 1, cap - 1u, f);
        fclose(f);
    }
    buf[n] = '\0';
    return n;
}

/* Row 24 of a dump, or NULL. */
static const char* last_row(const char* dump) {
    const char* p = dump;
    int row;
    for (row = 1; row < 24 && p != NULL; row++) {
        p = strchr(p, '\n');
        p = p != NULL ? p + 1 : NULL;
    }
    return p;
}

int main(int argc, char** argv) {
    const sel_host* host = sel_host_default();
    const sel_tag* desc;
    const sel_tag* tags;
    sel_engine_config cfg;
    sel_engine* e;
    ui_hooks h;
    void* ui;
    char keys[1024];
    FILE* f;
    uint32_t calls, elapsed = 0;
    if (argc < 2) {
        fputs("usage: text_ui_test <scratch dir>\n", stderr);
        return 2;
    }
    snprintf(keys, sizeof keys, "%s/text_ui_wait.keys", argv[1]);
    f = fopen(keys, "wb");
    if (f == NULL) {
        return 2;
    }
    fprintf(f, "wait %u\nq\n", WAIT_MS);
    fclose(f);

    sel_registry_init(host);
    desc = sel_registry_find(SEL_PLUGIN_KIND_UI, "text");
    /* manifest descriptors carry only static tags; resolve loads the module (as apps/selecta/main.c ui_resolve) */
    tags = desc != NULL ? sel_plugin_resolve((const sel_tag*)sel_tag_find(desc, SEL_PLUGIN_TAGS, 0)) : NULL;
    h.open = (sel_ui_open_fn)sel_tag_find(tags, SEL_UI_OPEN, 0);
    h.wait = (sel_ui_wait_fn)sel_tag_find(tags, SEL_UI_WAIT, 0);
    h.close = (sel_ui_close_fn)sel_tag_find(tags, SEL_UI_CLOSE, 0);
    if (h.open == NULL || h.wait == NULL || h.close == NULL) {
        puts("FAIL the text UI plugin is not registered");
        return 1;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.registry_count = sel_registry_count;
    cfg.registry_get = sel_registry_get;
    e = sel_engine_create(host, &cfg);
    if (e == NULL) {
        return 1;
    }

    /* Clockless shell: the wait is counted in turns, exactly. One call reads
     * the wait line, WAIT_MS / TURN_MS calls burn it, one reads `q`. */
    ui = open_ui(host, e, &h, keys);
    CHECK(ui != NULL, "open failed");
    if (ui != NULL) {
        calls = run(host, e, &h, ui, TURN_MS, 5000u, &elapsed);
        CHECK(calls == 1u + WAIT_MS / TURN_MS + 1u, "clockless: %u UI_WAIT calls, want %u", (unsigned)calls,
              (unsigned)(1u + WAIT_MS / TURN_MS + 1u));
        h.close(ui);
    }

    /* Device-clocked shell: timeout 0, the turn takes wall time. The wait
     * must end (it hung before the fix) and must not end early. */
    ui = open_ui(host, e, &h, keys);
    CHECK(ui != NULL, "open failed");
    if (ui != NULL) {
        calls = run(host, e, &h, ui, 0u, 3000u, &elapsed);
        CHECK(calls != 0u, "clocked: the keys-file wait never ended (%u ms)", (unsigned)elapsed);
        CHECK(calls == 0u || elapsed >= WAIT_MS, "clocked: quit after %u ms, before the %u ms wait",
              (unsigned)elapsed, (unsigned)WAIT_MS);
        h.close(ui);
    }

    /* I355: with no song and no --exec the first frame is the start screen; any key ends it and is handled as
     * usual (Space runs its normal binding), and the header row returns. */
    {
        static char dump[8192], keys2[1024], dpath[1024];
        const char* row24;
        uint32_t i;
        snprintf(keys2, sizeof keys2, "%s/text_ui_splash.keys", argv[1]);
        snprintf(dpath, sizeof dpath, "%s/text_ui_splash.dump", argv[1]);
        f = fopen(keys2, "wb");
        if (f == NULL) {
            return 2;
        }
        fprintf(f, "wait 60\nSpace\nwait 60\nq\n");
        fclose(f);
        remove(dpath);
        dump_path = dpath;
        ui = open_ui(host, e, &h, keys2);
        CHECK(ui != NULL, "splash: open failed");
        if (ui != NULL) {
            int r = h.wait(ui, TURN_MS); /* the first frame */
            read_dump(dump, sizeof dump);
            row24 = last_row(dump);
            CHECK(row24 != NULL && strstr(row24, "sPACE t0 sTART!") != NULL, "splash: row 24 of the first frame is '%s'",
                  row24 != NULL ? row24 : "(none)");
            CHECK(strstr(dump, "[Browse]") == NULL, "splash: the top bar shows on the first frame");
            for (i = 0; r >= 0 && i < 40u; i++) {
                r = h.wait(ui, TURN_MS);
                read_dump(dump, sizeof dump);
                if (strstr(dump, "sPACE t0 sTART!") == NULL) {
                    break;
                }
            }
            CHECK(strstr(dump, "sPACE t0 sTART!") == NULL, "splash: still shown after Space");
            CHECK(strstr(dump, "[Browse]") != NULL, "splash: the top bar did not return after Space");
            /* I1222g: the player bar and the top bar are drawn from the shared uimodel (sel_uim_frame, sel_uim_layout_compute_text);
             * the sentinels prove the draws ran, the dump shows the content. 24 rows is the one-row form: no status, no hint row. */
            {
                sel_ui_stats_fn stats = (sel_ui_stats_fn)sel_tag_find(tags, SEL_UI_STATS, 0);
                const sel_tag* st = stats != NULL ? stats(ui) : NULL;
                uintptr_t bar = st != NULL ? (uintptr_t)sel_tag_find(st, SEL_UI_STAT_PLAYER_BAR, 0) : 0u;
                uintptr_t top = st != NULL ? (uintptr_t)sel_tag_find(st, SEL_UI_STAT_TOPBAR_DRAWS, 0) : 0u;
                CHECK((bar & 0xFFFFu) > 0u && top > 0u, "player bar draws %u, top bar draws %u: the shared frame did not run",
                      (unsigned)(bar & 0xFFFFu), (unsigned)top);
                CHECK((bar >> 16) == 1u, "player bar has %u rows at 24 rows, want the one-row form", (unsigned)(bar >> 16));
            }
            CHECK(strstr(dump, "[Home]") != NULL && strstr(dump, "What do you want to play?") != NULL, "top bar labels missing");
            CHECK(strstr(dump, "Volume") != NULL && strstr(dump, "--:--") != NULL, "player bar volume or clock missing");
            CHECK(strstr(dump, "Up Down Move") == NULL && strstr(dump, "Quit") == NULL, "a hint row is still drawn");
            h.close(ui);
        }
        dump_path = NULL;
    }

    /* I1222h: the sidebar is drawn from the shared side stack (sel_uim_side_stack over the door table, sel_uim_chips_flow for the chips).
     * 120x40: the labelled sidebar (doors below the top bar's Home and Search, the Your Library header, the six chip labels);
     * 60x24: the icon rail, letters only. The sentinel proves the draw ran. */
    {
        static char dump[16384], keys4[1024], dpath4[1024];
        static const char* const sizes[2] = {"120x40", "60x24"};
        uint32_t z, i;
        snprintf(keys4, sizeof keys4, "%s/text_ui_side.keys", argv[1]);
        snprintf(dpath4, sizeof dpath4, "%s/text_ui_side.dump", argv[1]);
        f = fopen(keys4, "wb");
        if (f == NULL) {
            return 2;
        }
        fprintf(f, "Space\nwait 60\nq\n");
        fclose(f);
        for (z = 0; z < 2u; z++) {
            remove(dpath4);
            dump_path = dpath4;
            size_arg = sizes[z];
            ui = open_ui(host, e, &h, keys4);
            size_arg = NULL;
            CHECK(ui != NULL, "sidebar %s: open failed", sizes[z]);
            if (ui != NULL) {
                int r = 0;
                for (i = 0; r >= 0 && i < 6u; i++) {
                    r = h.wait(ui, TURN_MS);
                }
                read_dump(dump, sizeof dump);
                {
                    sel_ui_stats_fn stats = (sel_ui_stats_fn)sel_tag_find(tags, SEL_UI_STATS, 0);
                    const sel_tag* st = stats != NULL ? stats(ui) : NULL;
                    uintptr_t sb = st != NULL ? (uintptr_t)sel_tag_find(st, SEL_UI_STAT_SIDEBAR_DRAWS, 0) : 0u;
                    CHECK(sb > 0u, "sidebar %s: the side stack was never drawn", sizes[z]);
                }
                if (z == 0u) {
                    const char* const want[] = {"Playlists", "Queue", "Now Playing", "Song Information", "Your Library", "[Playlists]",
                                                "[Albums]", "[Artists]", "[Sources]", "[Local Files]"};
                    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
                        CHECK(strstr(dump, want[i]) != NULL, "sidebar 120x40: '%s' missing", want[i]);
                    }
                } else {
                    CHECK(strstr(dump, "Your Library") == NULL && strstr(dump, "Song Information") == NULL,
                          "sidebar 60x24: the rail drew labels");
                    CHECK(strstr(dump, "\n P") != NULL || strstr(dump, "\n F") != NULL || strstr(dump, "\n Q") != NULL,
                          "sidebar 60x24: no door letters in the rail");
                }
                h.close(ui);
            }
            dump_path = NULL;
        }
    }

    /* I1367 (twin of I623): Escape with nothing open asks "Quit Selecta?"; Escape cancels and keeps running, Enter quits. */
    {
        static char dump[8192], keys3[1024], dpath3[1024];
        uint32_t i;
        int r = 0, asked = 0, cancelled = 0;
        snprintf(keys3, sizeof keys3, "%s/text_ui_esc.keys", argv[1]);
        snprintf(dpath3, sizeof dpath3, "%s/text_ui_esc.dump", argv[1]);
        f = fopen(keys3, "wb");
        if (f == NULL) {
            return 2;
        }
        fprintf(f, "Space\nwait 60\nEscape\nwait 60\nEscape\nwait 60\nEscape\nwait 60\nEnter\nwait 600\n");
        fclose(f);
        remove(dpath3);
        dump_path = dpath3;
        ui = open_ui(host, e, &h, keys3);
        CHECK(ui != NULL, "esc quit: open failed");
        if (ui != NULL) {
            int quit_at = -1;
            for (i = 0; r >= 0 && i < 120u; i++) {
                r = h.wait(ui, TURN_MS);
                read_dump(dump, sizeof dump);
                if (strstr(dump, "Quit Selecta?") != NULL) {
                    asked++;
                } else if (asked > 0 && !cancelled) {
                    cancelled = 1; /* the second Escape closed the prompt and the UI still runs */
                    CHECK(r >= 0, "esc quit: Escape in the confirm quit the UI");
                    CHECK(strstr(dump, "Enter Quit  Esc Cancel") == NULL, "esc quit: prompt text left after cancel");
                }
                if (r < 0) {
                    quit_at = (int)i;
                }
            }
            CHECK(asked > 0, "esc quit: Escape with nothing open showed no 'Quit Selecta?' prompt");
            CHECK(cancelled, "esc quit: Escape did not cancel the prompt");
            CHECK(quit_at >= 0, "esc quit: Enter on the prompt did not quit");
            h.close(ui);
        }
        dump_path = NULL;
    }

    /* I1423: Backspace at the root steps back or does nothing; it never asks to quit (only Escape at the root does).
     * The last wait outlasts the 40 turns: the end of a keys file ends the UI (r < 0), which is not a quit. */
    {
        static char dump[8192], keys4[1024], dpath4[1024];
        uint32_t i;
        int r = 0, asked = 0;
        snprintf(keys4, sizeof keys4, "%s/text_ui_bksp.keys", argv[1]);
        snprintf(dpath4, sizeof dpath4, "%s/text_ui_bksp.dump", argv[1]);
        f = fopen(keys4, "wb");
        if (f == NULL) {
            return 2;
        }
        fprintf(f, "Space\nwait 60\nBackspace\nwait 60\nBackspace\nwait 5000\n");
        fclose(f);
        remove(dpath4);
        dump_path = dpath4;
        ui = open_ui(host, e, &h, keys4);
        CHECK(ui != NULL, "backspace root: open failed");
        if (ui != NULL) {
            for (i = 0; r >= 0 && i < 40u; i++) {
                r = h.wait(ui, TURN_MS);
                read_dump(dump, sizeof dump);
                asked += strstr(dump, "Quit Selecta?") != NULL;
            }
            CHECK(asked == 0, "backspace root: Backspace asked to quit");
            CHECK(r >= 0, "backspace root: Backspace quit the UI");
            h.close(ui);
        }
        dump_path = NULL;
    }

    /* I1544e: the Jam panel and the Added by column. A jam with one guest and one of their songs in the queue: J shows
     * the code, the guest and the Kick hint; Escape closes it and the queue row names the guest. I1544g: on a 120x50 UTF-8
     * grid the panel also draws the join QR in half blocks, module for module as sel_jam_qr encodes the join URL. */
    {
        static char dump[16384], keys5[1024], dpath5[1024], pool[4096];
        static const char* const join_url = "http://192.168.0.198:50001/j/0123456789abcdef0123456789abcdef";
        sel_jam* jam;
        uint32_t i, gid;
        int r = 0, panel = 0, by = 0, qr = 0, side = 0, link = 0;
        snprintf(keys5, sizeof keys5, "%s/text_ui_jam.keys", argv[1]);
        snprintf(dpath5, sizeof dpath5, "%s/text_ui_jam.dump", argv[1]);
        f = fopen(keys5, "wb");
        if (f == NULL) {
            return 2;
        }
        fprintf(f, "Space\nwait 60\nJ\nwait 200\nEscape\nwait 5000\n");
        fclose(f);
        CHECK(sel_engine_send_line(e, "JAM_START", pool, sizeof pool) == 0, "jam: JAM_START refused");
        CHECK(sel_engine_send_line(e, "QUEUE_ADD /jam/test.mod", pool, sizeof pool) == 0, "jam: QUEUE_ADD refused");
        CHECK(sel_engine_send_line(e, "VIEW_SHOW queue", pool, sizeof pool) == 0, "jam: VIEW_SHOW refused");
        sel_engine_pump(e, NULL, NULL);
        sel_engine_jam_set_url(e, join_url); /* what the guest server glue publishes while it listens */
        jam = sel_engine_jam(e);
        gid = sel_jam_join(jam, "Anna");
        CHECK(jam->active && gid != 0u, "jam: no session or guest");
        if (jam->active && gid != 0u && sel_engine_state(e)->queue_count > 0u) {
            jam->added[0].entry_id = sel_engine_state(e)->queue[sel_engine_state(e)->queue_count - 1u].id; /* test poke: the row is Anna's */
            jam->added[0].guest_id = gid;
            jam->added_count = 1u;
        }
        remove(dpath5);
        dump_path = dpath5;
        size_arg = "120x50";
        ui = open_ui(host, e, &h, keys5);
        size_arg = NULL;
        CHECK(ui != NULL, "jam: open failed");
        if (ui != NULL) {
            for (i = 0; r >= 0 && i < 60u; i++) {
                r = h.wait(ui, TURN_MS);
                read_dump(dump, sizeof dump);
                panel |= strstr(dump, "Code  ") != NULL && strstr(dump, "Anna") != NULL && strstr(dump, "Kick Guest") != NULL;
                by |= strstr(dump, "by Anna") != NULL && strstr(dump, "Kick Guest") == NULL;
                qr |= strstr(dump, "Kick Guest") != NULL && dump_has_qr(dump, join_url, &side);
                link |= strstr(dump, "Kick Guest") != NULL && dump_has_link(dump, join_url);
            }
            CHECK(panel, "jam: J did not show the Jam panel with the code and the guest");
            CHECK(side > 0 && qr, "jam: the Jam panel did not draw the %dx%d join QR in half blocks", side, side);
            CHECK(link, "jam: the Link rows of the Jam panel do not join to the whole join URL %s (cut at the panel edge)", join_url);
            CHECK(by, "jam: the queue row did not show 'by Anna' after Escape");
            h.close(ui);
        }
        dump_path = NULL;
        (void)sel_engine_send_line(e, "JAM_END", pool, sizeof pool);
        sel_engine_pump(e, NULL, NULL);
    }

    sel_engine_destroy(e);
    printf("%s text-ui-keys-wait\n", failures ? "FAIL" : "ok");
    return failures ? 1 : 0;
}
