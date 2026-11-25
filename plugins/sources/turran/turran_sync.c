/* The Turran file-list sync (row I1521b). filelist.zip (22 MB, rebuilt daily) lists the whole FTP; only the music tree is
 * kept. The zip is streamed to disk and its member inflated to disk (sel_archive_extract_file), so neither is held in memory:
 * the same path the Modland sync uses on the Amiga. */
#include "turran_sync.h"
#include "turran_row.h"

#include "archive/archive.h"

#include <selecta/catalogue.h>
#include <selecta/net.h>

#include <stdlib.h>
#include <string.h>

#define TURRAN_FULL_AGE (30 * SEL_UHC_SYNC_DAY)
#define TURRAN_MAX_LIST (256u * 1024u * 1024u)
#define TURRAN_STATE_FULL "turran_full"
#define TURRAN_FIRST_BYTE_MS 30000u

int sel_turran_list_parse(FILE* f, sel_uhc_sync_sink* s) {
    char line[1024];
    int n = 0;

    if (f == NULL) {
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL && !s->failed) {
        char* field[4];
        char* p = line;
        char* slash;
        const char* artist;
        int i;

        line[strcspn(line, "\r\n")] = '\0';
        n++;
        for (i = 0; i < 4; i++) {
            field[i] = p;
            p = strchr(p, '|');
            if (p == NULL) {
                break;
            }
            *p++ = '\0';
        }
        if (i < 3 || (slash = strrchr(field[2], '/')) == NULL) {
            continue;
        }
        *slash = '\0';
        artist = strrchr(field[2], '/');
        artist = artist != NULL ? artist + 1 : field[2];
        s->size = strtoll(field[1], NULL, 10);
        s->md5 = field[3];
        /* shortcut: artist = parent directory; the music tree layout (Collection/music/<group or artist>/...) is unverified */
        sel_turran_row(&s->sink, field[2], slash + 1, "", artist, "");
    }
    s->md5 = "";
    s->size = 0;
    return n;
}

static int base_ok(const char* b) {
    return b != NULL && (strncmp(b, "http://", 7) == 0 || strncmp(b, "https://", 8) == 0);
}

int sel_turran_sync(const sel_host* host, const char* arg, int64_t now, sel_uhc_sync_stats* st) {
    const sel_net* net = host->net != NULL ? host->net(host) : NULL;
    const sel_catalogue* cat = host->catalogue != NULL ? host->catalogue(host) : NULL;
    const char* env = getenv("SELECTA_TURRAN_FILES");
    const char* base = base_ok(env) ? env : base_ok(arg) ? arg : "https://uhc.megaburken.net/turran";
    sel_uhc_sync_sink* s;
    char dir[512];
    char zip[600];
    char txt[600];
    char url[700];
    char last[24];
    size_t bl = strlen(base);
    uint32_t len = 0;
    uint32_t got_txt = 0;
    unsigned long got = 0;
    int full;
    int ok;
    FILE* f;

    memset(st, 0, sizeof *st);
    if (net == NULL || cat == NULL || !cat->cache_dir(host, "turran", dir, sizeof dir) || !cat->begin(host, "turran")) {
        return 0;
    }
    if (sel_uhc_sync_fresh(host, cat, now)) {
        cat->abort(host);
        st->fresh = 1;
        return 1;
    }
    full = !cat->state_get(host, TURRAN_STATE_FULL, last, sizeof last - 1u, &len) || len >= sizeof last;
    if (!full) {
        last[len] = '\0';
        full = now - strtoll(last, NULL, 10) >= TURRAN_FULL_AGE;
    }
    while (bl > 0 && base[bl - 1u] == '/') {
        bl--;
    }
    snprintf(zip, sizeof zip, "%s/%s.zip", dir, full ? "filelist" : "lastfiles");
    snprintf(txt, sizeof txt, "%s/%s.txt", dir, full ? "filelist" : "lastfiles");
    snprintf(url, sizeof url, "%.*s/%s.zip", (int)bl, base, full ? "filelist" : "lastfiles");
    ok = net->get_file_wait(host, url, zip, TURRAN_FIRST_BYTE_MS, &st->requests, &got) == 200 &&
         sel_archive_extract_file(host, zip, full ? "filelist.txt" : "lastfiles.txt", TURRAN_MAX_LIST, txt, &got_txt, NULL);
    st->bytes = (uint32_t)got;
    remove(zip);
    s = ok ? (sel_uhc_sync_sink*)calloc(1, sizeof *s) : NULL;
    if (s != NULL) {
        sel_uhc_sync_sink_init(s, host, cat, "turran", st);
        f = fopen(txt, "rb");
        ok = sel_turran_list_parse(f, s) >= 0 && !s->failed;
        if (f != NULL) {
            fclose(f);
        }
        free(s);
    } else {
        ok = 0;
    }
    remove(txt);
    if (!ok) {
        cat->abort(host);
        return 0;
    }
    sel_uhc_sync_stamp(host, cat, now);
    if (full) {
        snprintf(last, sizeof last, "%lld", (long long)now);
        cat->state_set(host, TURRAN_STATE_FULL, last, (uint32_t)strlen(last));
    }
    return cat->commit(host);
}
