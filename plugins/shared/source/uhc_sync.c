/* The UHC bulk catalogue sync (row I1521b). See uhc_sync.h. */
#include "source/uhc_sync.h"

#include <selecta/net.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UHC_SYNC_FIRST_BYTE_MS 30000u /* the whole AMP index is ~15 MB; the server builds it before the first byte */
#define UHC_SYNC_STATE "uhc_synced"

/* AMP rows pass the source id as format and keep the format as the name prefix ("XM.Celtic waves"); every other source
 * passes the extension. shortcut: prefix rule only fits AMP keys, upgrade if another source passes its id. */
static const char* row_format(const sel_uhc_sync_sink* s, const char* path, const char* format, char* buf, size_t n) {
    const char* base;
    size_t i;

    if (format != NULL && format[0] != '\0' && strcmp(format, s->source_id) != 0) {
        return format;
    }
    base = strrchr(path, '/');
    base = base != NULL ? base + 1 : path;
    for (i = 0; i + 1 < n && base[i] != '\0' && base[i] != '.'; i++) {
        buf[i] = (char)tolower((unsigned char)base[i]);
    }
    buf[i] = '\0';
    return base[i] == '.' ? buf : "";
}

static int sink_row(void* ctx, const char* path, const char* title, const char* artist, const char* format) {
    sel_uhc_sync_sink* s = (sel_uhc_sync_sink*)ctx;
    sel_catalogue_song song;
    char fmt[16];

    memset(&song, 0, sizeof song);
    song.path = path;
    song.format = row_format(s, path, format, fmt, sizeof fmt);
    song.artist = artist != NULL ? artist : "";
    song.album = "";
    song.name = title != NULL ? title : "";
    song.md5 = s->md5 != NULL ? s->md5 : "";
    song.size = s->size;
    if (!s->cat->song(s->host, &song)) {
        s->failed = 1;
        return 0;
    }
    s->st->rows++;
    if (s->st->rows % 1000u == 0) {
        s->cat->progress(s->host, s->st->rows, 0);
    }
    if (s->genre[0] != '\0' && strlen(path) < SEL_UHC_SYNC_PATH) {
        if (s->note_n == SEL_UHC_SYNC_NOTES && !sel_uhc_sync_sink_flush(s)) {
            s->failed = 1;
            return 0;
        }
        strcpy(s->note_path[s->note_n], path);
        strcpy(s->note_genre[s->note_n], s->genre);
        s->note_n++;
    }
    return 1;
}

void sel_uhc_sync_sink_init(sel_uhc_sync_sink* s, const sel_host* host, const sel_catalogue* cat, const char* source_id,
                            sel_uhc_sync_stats* st) {
    memset(s, 0, sizeof *s);
    s->sink.ctx = s;
    s->sink.row = sink_row;
    s->host = host;
    s->cat = cat;
    s->source_id = source_id;
    s->st = st;
    s->md5 = "";
}

int sel_uhc_sync_sink_flush(sel_uhc_sync_sink* s) {
    sel_catalogue_sticker stickers[SEL_UHC_SYNC_NOTES];
    sel_catalogue_note notes[SEL_UHC_SYNC_NOTES];
    uint32_t i;
    int32_t r;

    for (i = 0; i < s->note_n; i++) {
        stickers[i].name = "genre";
        stickers[i].value = s->note_genre[i];
        memset(&notes[i], 0, sizeof notes[i]);
        notes[i].path = s->note_path[i];
        notes[i].stickers = &stickers[i];
        notes[i].sticker_n = 1;
    }
    r = s->note_n > 0 ? s->cat->annotate(s->host, notes, s->note_n) : 0;
    s->note_n = 0;
    return r >= 0;
}

int sel_uhc_sync_fresh(const sel_host* host, const sel_catalogue* cat, int64_t now) {
    char buf[24];
    uint32_t len = 0;

    if (!cat->state_get(host, UHC_SYNC_STATE, buf, sizeof buf - 1u, &len) || len >= sizeof buf) {
        return 0;
    }
    buf[len] = '\0';
    return now - strtoll(buf, NULL, 10) < SEL_UHC_SYNC_DAY;
}

void sel_uhc_sync_stamp(const sel_host* host, const sel_catalogue* cat, int64_t now) {
    char buf[24];

    snprintf(buf, sizeof buf, "%lld", (long long)now);
    cat->state_set(host, UHC_SYNC_STATE, buf, (uint32_t)strlen(buf));
}

static void take_genre(void* ctx, const char* genre) {
    sel_uhc_sync_sink* s = (sel_uhc_sync_sink*)ctx;

    snprintf(s->genre, sizeof s->genre, "%s", genre != NULL ? genre : "");
}

static int base_ok(const char* b) {
    return b != NULL && (strncmp(b, "http://", 7) == 0 || strncmp(b, "https://", 8) == 0);
}

int sel_uhc_sync(const sel_host* host, const char* source_id, const char* base_env, const char* searchtype, sel_uhc_row_fn row,
                 int64_t now, sel_uhc_sync_stats* st) {
    const sel_net* net = host->net != NULL ? host->net(host) : NULL;
    const sel_catalogue* cat = host->catalogue != NULL ? host->catalogue(host) : NULL;
    const char* env = base_env != NULL ? getenv(base_env) : NULL;
    /* SYNC-AGAIN-D4F7: never the sync argument; every UI sends the source's site home there (amp.dascene.net answers 403,
     * www.modules.pl 302), so AMP and Modules.pl never synced. */
    const char* base = base_ok(env) ? env : "https://uhc.megaburken.net";
    sel_uhc_sync_sink* s;
    char dir[512];
    char path[600];
    char url[700];
    size_t bl = strlen(base);
    unsigned long got = 0;
    FILE* f;
    int rows;
    int ok;

    memset(st, 0, sizeof *st);
    if (net == NULL || cat == NULL || !cat->cache_dir(host, source_id, dir, sizeof dir) || !cat->begin(host, source_id)) {
        return 0;
    }
    if (sel_uhc_sync_fresh(host, cat, now)) {
        cat->abort(host);
        st->fresh = 1;
        return 1;
    }
    while (bl > 0 && base[bl - 1u] == '/') {
        bl--;
    }
    snprintf(path, sizeof path, "%s/uhc-index.json", dir);
    snprintf(url, sizeof url, "%.*s/uhcsearch?format=json&searchtype=%s&searchwords=", (int)bl, base, searchtype);
    if (net->get_file_wait(host, url, path, UHC_SYNC_FIRST_BYTE_MS, &st->requests, &got) != 200) {
        remove(path);
        cat->abort(host);
        return 0;
    }
    st->bytes = (uint32_t)got;
    s = (sel_uhc_sync_sink*)calloc(1, sizeof *s); /* ~15 KB of note buffers: heap, not the 68k stack */
    if (s == NULL) {
        remove(path);
        cat->abort(host);
        return 0;
    }
    sel_uhc_sync_sink_init(s, host, cat, source_id, st);
    f = fopen(path, "rb");
    rows = f != NULL ? sel_uhc_parse_ext(f, row, take_genre, &s->sink) : -1;
    if (f != NULL) {
        fclose(f);
    }
    remove(path);
    ok = rows >= 0 && !s->failed && sel_uhc_sync_sink_flush(s);
    free(s);
    if (!ok) {
        cat->abort(host);
        return 0;
    }
    sel_uhc_sync_stamp(host, cat, now);
    return cat->commit(host);
}
