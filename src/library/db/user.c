/* User data writes and reads (plan 2026-10-25-m3-library.md Phase 6, I170): finished plays and skips in
 * `history`, LIKE and KEEP in `liked` and `kept`, per-song replayer options as the sticker "rp.config".
 * One request, SEL_LIB_REQ_USER, runs on the worker like every other library request. */
#include "db_internal.h"
#include "folders.h"
#include <selecta/gui/gui_genart.h>
#include <selecta/library_item.h>
#include "../composer.h"
#include "../source.h"
#include "../uadedb.h"
#include <selecta/uimodel/siinfo.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The format of a play (I678j): the songs row's, else the lower-case extension of the key ("" when it has none or it is not 1..5 letters or digits). */
static void play_format(const char* key, char* out, size_t cap) {
    const char* dot = strrchr(key, '.');
    size_t n, i;
    out[0] = '\0';
    if (dot == NULL || strchr(dot, '/') != NULL) return;
    n = strlen(dot + 1);
    if (n < 1 || n > 5 || n >= cap) return;
    for (i = 0; i < n; i++) {
        char c = dot[1 + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) { out[0] = '\0'; return; }
        out[i] = c;
    }
    out[n] = '\0';
}

static int user_exec(sqlite3* db, const char* sql, const sel_user_op* op, int shape) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
    if (shape == 1) { /* history: played_at, skipped, duration */
        sqlite3_bind_int64(st, 2, op->at);
        sqlite3_bind_int(st, 3, op->skipped != 0);
        if (op->duration_ms > 0) sqlite3_bind_int(st, 4, op->duration_ms);
        {
            char fmt[8];
            play_format(op->key, fmt, sizeof fmt);
            if (fmt[0] != '\0') sqlite3_bind_text(st, 5, fmt, -1, SQLITE_TRANSIENT);
        }
    } else if (shape == 2) { /* liked, kept */
        sqlite3_bind_int64(st, 2, op->at);
    } else if (shape == 3) { /* sticker set */
        sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 3, op->value, -1, SQLITE_STATIC);
    } else if (shape == 4) { /* sticker delete */
        sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
    }
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

static int64_t flag_rows(sqlite3* db) {
    sqlite3_stmt* st = NULL;
    int64_t n = 0;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM flags", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    return n;
}

/* sounds-wrong.txt: one "key<TAB>note" line per wrong-flagged song, in key order. */
static int flags_export(sqlite3* db, const char* path, int64_t* lines) {
    sqlite3_stmt* st = NULL;
    FILE* f;
    int rc = sqlite3_prepare_v2(db, "SELECT key, COALESCE(note, '') FROM flags WHERE wrong = 1 ORDER BY key", -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    f = fopen(path, "w");
    if (f == NULL) {
        sqlite3_finalize(st);
        return SQLITE_CANTOPEN;
    }
    *lines = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        fprintf(f, "%s\t%s\n", (const char*)sqlite3_column_text(st, 0), (const char*)sqlite3_column_text(st, 1));
        (*lines)++;
    }
    sqlite3_finalize(st);
    return fclose(f) == 0 ? SQLITE_OK : SQLITE_IOERR;
}

/* Runs `sql` with up to three text parameters; a NULL argument binds nothing. */
static int exec_text3(sqlite3* db, const char* sql, const char* a, const char* b, const char* c) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    if (a != NULL) sqlite3_bind_text(st, 1, a, -1, SQLITE_STATIC);
    if (b != NULL) sqlite3_bind_text(st, 2, b, -1, SQLITE_STATIC);
    if (c != NULL) sqlite3_bind_text(st, 3, c, -1, SQLITE_STATIC);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

/* NOTE: the note replaces the song's row in `notes` and a "comment" row joins pending_push (the optional
 * DEViLBOX push drains that queue; this library never sends anything itself). */
static int note_set(sqlite3* db, const char* key, const char* text) {
    int rc;
    if (text == NULL || text[0] == '\0') return exec_text3(db, "DELETE FROM notes WHERE key = ?1", key, NULL, NULL);
    rc = exec_text3(db, "INSERT OR REPLACE INTO notes(key, note) VALUES(?1, ?2)", key, text, NULL);
    if (rc != SQLITE_OK) return rc;
    return exec_text3(db,
                      "INSERT INTO pending_push(kind, key, payload, created) VALUES('comment', ?1, ?2,"
                      " CAST(strftime('%s', 'now') AS INTEGER))", key, text, NULL);
}

/* TAG_EDIT: the edit lives in the sticker "tag.<field>" (re-applied by SEL_SONG_TAG_KEEP on every upsert) and is
 * written to the songs row now, so queries, FTS and display all read the one songs column. */
static int tag_edit(sqlite3* db, const char* key, const char* field, const char* value) {
    static const char* const fields[] = {"artist", "name", "album", "genre"};
    char sticker[24];
    char sql[96];
    size_t i;
    int rc;

    for (i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        if (strcmp(field, fields[i]) == 0) break;
    }
    if (i == sizeof fields / sizeof fields[0]) return SQLITE_MISUSE;
    snprintf(sticker, sizeof sticker, "tag.%s", field);
    if (value == NULL || value[0] == '\0') {
        return exec_text3(db, "DELETE FROM stickers WHERE key = ?1 AND name = ?2", key, sticker, NULL);
    }
    rc = exec_text3(db, "INSERT OR REPLACE INTO stickers(key, name, value) VALUES(?1, ?2, ?3)", key, sticker, value);
    if (rc != SQLITE_OK) return rc;
    snprintf(sql, sizeof sql, "UPDATE songs SET %s = ?2 WHERE key = ?1", field);
    return exec_text3(db, sql, key, value, NULL);
}

/* I1276: the key that owns the STIL notes of a song. STIL stickers are stored only on `hvsc:<path>` (path relative to the HVSC root);
 * the same file also lives as `modland:pub/modules/HVSC/<path>` (the Modland mirror of HVSC) and as a playlist URL
 * `http://hvsc.c64.org/download/C64Music/<path>` (percent-encoded). All three share the HVSC path, which is the exact identity: md5 is empty on
 * Modland rows until they are hashed and a URL key has no songs row at all, so dup_of cannot link them. Any other key owns itself.
 * The mapping reads the key only; no sticker is copied. */
void sel_stil_owner_key(const char* key, char* out, size_t cap) {
    static const char modland[] = "modland:pub/modules/HVSC/";
    char norm[SEL_SONG_KEY_MAX];

    if (cap == 0) return;
    /* I1300: the URL form is mapped by the one URL-to-key function (sel_song_key_of_url); a URL it does not know stays as it is. */
    if (!sel_song_key_of_url(key, norm, sizeof norm)) snprintf(norm, sizeof norm, "%s", key);
    if (strncmp(norm, modland, sizeof modland - 1u) == 0) {
        snprintf(out, cap, "hvsc:%s", norm + sizeof modland - 1u);
    } else {
        snprintf(out, cap, "%s", norm);
    }
}

/* I1440g: one SID song -> its DeepSID key `hvsc:<path>` (design 2.1), written to out. Returns the route that found it (SEL_DEEPSID_*) or
 * SEL_DEEPSID_NONE with out empty. DeepSID joins on the HVSC path, never on md5. Routes in order: the hvsc source row itself; a Modland
 * `pub/modules/HVSC/<p>` path (sel_stil_owner_key, the one mapper); the full-file md5 of an hvsc row (songs_md5); the
 * `MUSICIANS|DEMOS|GAMES/...` tail of a path, kept only when an hvsc row has exactly that path; the title + composer twin (hvsc_twin, I1465).
 * shortcut: no `cgsc:` keys, the db holds no CGSC source rows yet; add the route when a cgsc source exists. */
static int hvsc_path_exists(sqlite3* db, const char* path) {
    sqlite3_stmt* st = NULL;
    int found = 0;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM songs WHERE source = 'hvsc' AND path = ?1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, path, -1, SQLITE_STATIC);
    found = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return found;
}

/* 1 when `w` (n bytes) is one whole word of the space-joined canon `s`. */
static int has_word(const char* s, const char* w, size_t n) {
    while (*s != '\0') {
        size_t m = strcspn(s, " ");

        if (m == n && memcmp(s, w, n) == 0) return 1;
        s += m;
        while (*s == ' ') s++;
    }
    return 0;
}

/* 1 when two composer spellings hold the same words in any order: HVSC's "Huelsbeck Chris" is Modland's "Chris Huelsbeck". */
static int same_words(const char* x, const char* y) {
    char a[SEL_COMPOSER_MAX], b[SEL_COMPOSER_MAX];
    const char* w = a;

    if (x == NULL || y == NULL || !sel_composer_canon(x, a, sizeof a) || !sel_composer_canon(y, b, sizeof b) || strlen(a) != strlen(b)) return 0;
    while (*w != '\0') {
        size_t m = strcspn(w, " ");

        if (!has_word(b, w, m)) return 0;
        w += m;
        while (*w == ' ') w++;
    }
    return 1;
}

/* I1465: a SID song of another source (a Modland RealSID rip, a local copy) with no md5 and a path that is not HVSC's: its twin is the one hvsc
 * row with the same title (underscores as spaces, any case) and the same composer words in any order. Two or more such rows: no key (ambiguous).
 * SidMon modules (.sid files on Amiga) are not SID songs. shortcut: the title compare scans the hvsc rows (no name index), once per art pass of a
 * song; add an index when it shows in a profile. */
static int hvsc_twin(sqlite3* db, const char* source, const char* path, char* out, size_t cap) {
    char name[256], artist[256];
    sqlite3_stmt* st = NULL;
    int hits = 0;

    name[0] = artist[0] = '\0';
    if (source == NULL ||
        sqlite3_prepare_v2(db,
                           "SELECT name, artist FROM songs WHERE source = ?1 AND path = ?2 AND name <> '' AND artist <> ''"
                           " AND (path LIKE '%.rsid' OR path LIKE '%.psid' OR (path LIKE '%.sid' AND COALESCE(format, '') NOT LIKE 'sidmon%'))",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, source, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, path, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) {
        snprintf(name, sizeof name, "%s", (const char*)sqlite3_column_text(st, 0));
        snprintf(artist, sizeof artist, "%s", (const char*)sqlite3_column_text(st, 1));
    }
    sqlite3_finalize(st);
    if (name[0] == '\0' ||
        sqlite3_prepare_v2(db, "SELECT path, artist FROM songs WHERE source = 'hvsc' AND lower(replace(name, '_', ' ')) = lower(replace(?1, '_', ' '))",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, name, -1, SQLITE_STATIC);
    while (hits < 2 && sqlite3_step(st) == SQLITE_ROW) {
        const char* p = (const char*)sqlite3_column_text(st, 0);

        if (p != NULL && same_words(artist, (const char*)sqlite3_column_text(st, 1)) && ++hits == 1) snprintf(out, cap, "hvsc:%s", p);
    }
    sqlite3_finalize(st);
    if (hits != 1) out[0] = '\0';
    return hits == 1;
}

/* PSID-PLAY-8C4F: 1 when every word of canon `s` is a word of canon `l`. */
static int words_in(const char* s, const char* l) {
    while (*s != '\0') {
        size_t m = strcspn(s, " ");

        if (!has_word(l, s, m)) return 0;
        s += m;
        while (*s == ' ') s++;
    }
    return 1;
}

/* Start and length of the longest word of canon `s` (0 when empty). */
static size_t longest_word(const char* s, const char** at) {
    size_t best = 0;

    *at = s;
    while (*s != '\0') {
        size_t m = strcspn(s, " ");

        if (m > best) {
            best = m;
            *at = s;
        }
        s += m;
        while (*s == ' ') s++;
    }
    return best;
}

/* Composer match for a PlaySID folder name: the same words in any order, or the shorter name's words all inside the other's ("Stephen C.
 * Biggs" vs HVSC "Biggs Stephen") when the shorter holds a word of 3+ letters, so a lone initial never matches a whole folder. */
static int composer_close(const char* a, const char* y) {
    char b[SEL_COMPOSER_MAX];
    const char* s;
    const char* w;

    if (y == NULL || !sel_composer_canon(y, b, sizeof b)) return 0;
    if (words_in(a, b) && words_in(b, a)) return 1;
    s = strlen(a) <= strlen(b) ? a : b;
    return words_in(s, s == a ? b : a) && longest_word(s, &w) >= 3u;
}

/* Title key: sel_title_canon ("&" as "and", no leading "the", punctuation and underscores as spaces), then ii/iii/iv as 2/3/4 and a
 * trailing "i"/"1" dropped, so "ace ii" = "Ace_2" and "last ninja i" = "The Last Ninja". */
static void psid_title(const char* name, char* out, size_t cap) {
    static const char* const roman[][2] = {{"ii", "2"}, {"iii", "3"}, {"iv", "4"}};
    char canon[256];
    const char* w = canon;
    size_t o = 0, i;

    out[0] = '\0';
    if (!sel_title_canon(name, canon, sizeof canon)) return;
    while (*w != '\0') {
        size_t m = strcspn(w, " ");
        const char* rep = w;
        size_t rl = m;

        for (i = 0; i < sizeof roman / sizeof roman[0]; i++) {
            if (strlen(roman[i][0]) == m && memcmp(w, roman[i][0], m) == 0) {
                rep = roman[i][1];
                rl = strlen(rep);
            }
        }
        if (o + rl + 2u > cap) break;
        if (o > 0) out[o++] = ' ';
        memcpy(out + o, rep, rl);
        o += rl;
        w += m;
        while (*w == ' ') w++;
    }
    out[o] = '\0';
    if (o > 2u && out[o - 2u] == ' ' && (out[o - 1u] == 'i' || out[o - 1u] == '1')) out[o - 2u] = '\0';
    /* spaces out, so "flimbo's" (canon "flimbo s") equals HVSC "Flimbos" */
    for (i = o = 0; out[i] != '\0'; i++) {
        if (out[i] != ' ') out[o++] = out[i];
    }
    out[o] = '\0';
}

int sel_playsid_hvsc_key(sqlite3* db, const char* key, size_t len, char* out, size_t cap) {
    static const char pre[] = "modland:pub/modules/PlaySID/";
    char comp[SEL_COMPOSER_MAX], canon[SEL_COMPOSER_MAX], name[256], want[256], have[256], like[SEL_COMPOSER_MAX + 2];
    const char *slash, *file, *dot, *w;
    size_t cl, wl;
    sqlite3_stmt* st = NULL;
    int hits = 0;

    if (cap == 0) return 0;
    out[0] = '\0';
    if (key == NULL || len <= sizeof pre - 1u || memcmp(key, pre, sizeof pre - 1u) != 0) return 0;
    key += sizeof pre - 1u;
    len -= sizeof pre - 1u;
    slash = memchr(key, '/', len);
    if (slash == NULL) return 0;
    cl = (size_t)(slash - key) < sizeof comp ? (size_t)(slash - key) : sizeof comp - 1u;
    memcpy(comp, key, cl);
    comp[cl] = '\0';
    /* the title is the last segment: "Mitch/coop-Dane/gloria.psid" is Mitch's "gloria" */
    for (file = key + len; file > slash + 1 && file[-1] != '/'; file--) {}
    for (dot = key + len; dot > file && *dot != '.'; dot--) {}
    if (dot == file) dot = key + len;
    snprintf(name, sizeof name, "%.*s", (int)(dot - file), file);
    psid_title(name, want, sizeof want);
    if (want[0] == '\0' || !sel_composer_canon(comp, canon, sizeof canon)) return 0;
    /* SQL prefilter on the composer's longest word; the word and title compare run in C */
    wl = longest_word(canon, &w);
    snprintf(like, sizeof like, "%%%.*s%%", (int)wl, w);
    if (sqlite3_prepare_v2(db, "SELECT path, name, artist FROM songs WHERE source = 'hvsc' AND artist LIKE ?1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, like, -1, SQLITE_STATIC);
    while (hits < 2 && sqlite3_step(st) == SQLITE_ROW) {
        const char* p = (const char*)sqlite3_column_text(st, 0);
        const char* n = (const char*)sqlite3_column_text(st, 1);

        if (p == NULL || n == NULL || !composer_close(canon, (const char*)sqlite3_column_text(st, 2))) continue;
        psid_title(n, have, sizeof have);
        if (strcmp(have, want) == 0 && ++hits == 1) snprintf(out, cap, "hvsc:%s", p);
    }
    sqlite3_finalize(st);
    if (hits != 1) out[0] = '\0';
    return hits == 1;
}

int sel_deepsid_key(sqlite3* db, const char* source, const char* path, const char* md5, char* out, size_t cap) {
    static const char* const roots[] = {"MUSICIANS/", "DEMOS/", "GAMES/"};
    char mk[SEL_SONG_KEY_MAX];
    sqlite3_stmt* st = NULL;
    size_t i;

    if (cap == 0) return SEL_DEEPSID_NONE;
    out[0] = '\0';
    if (path == NULL) return SEL_DEEPSID_NONE;
    if (source != NULL && strcmp(source, "hvsc") == 0) {
        snprintf(out, cap, "hvsc:%s", path);
        return SEL_DEEPSID_HVSC;
    }
    if (source != NULL && strcmp(source, "modland") == 0) {
        snprintf(mk, sizeof mk, "modland:%s", path);
        sel_stil_owner_key(mk, out, cap);
        if (strncmp(out, "hvsc:", 5) == 0) return SEL_DEEPSID_MODLAND;
        out[0] = '\0';
    }
    if (md5 != NULL && md5[0] != '\0' &&
        sqlite3_prepare_v2(db, "SELECT path FROM songs WHERE md5 = ?1 AND source = 'hvsc' LIMIT 1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, md5, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) snprintf(out, cap, "hvsc:%s", (const char*)sqlite3_column_text(st, 0));
        sqlite3_finalize(st);
        if (out[0] != '\0') return SEL_DEEPSID_MD5;
    }
    for (i = 0; i < sizeof roots / sizeof roots[0]; i++) {
        const char* tail = path;
        size_t rl = strlen(roots[i]);

        while ((tail = strstr(tail, roots[i])) != NULL) {
            if ((tail == path || tail[-1] == '/') && hvsc_path_exists(db, tail)) {
                snprintf(out, cap, "hvsc:%s", tail);
                return SEL_DEEPSID_SUFFIX;
            }
            tail += rl;
        }
    }
    if (hvsc_twin(db, source, path, out, cap)) return SEL_DEEPSID_TWIN;
    return SEL_DEEPSID_NONE;
}

/* I1465a (design 3): the one meta key of a song, the key its artwork, Demozoo and DeepSID rows hang off. Routes, first hit wins: the SID family
 * (sel_deepsid_key -> `hvsc:<path>`); the same non-empty md5 (the hvsc, then amp, then lowest-key row of the group); the unique title + composer twin
 * on the same platform family (the lower of the two keys, so both copies agree); else the song's own key. The answer is cached in song_meta_key.
 * shortcut: no uade_key route (no index on uade_key, a scan per art pass); a cached row is not refreshed when a twin is added later, `DELETE FROM
 * song_meta_key` re-resolves; the title compare scans songs once per song (cached). */
static void meta_norm(const char* in, char* out, size_t cap) {
    size_t i = 0;

    for (; *in != '\0' && i + 1u < cap; in++) out[i++] = *in == '_' ? ' ' : (*in >= 'A' && *in <= 'Z' ? (char)(*in + 32) : *in);
    out[i] = '\0';
}

static int meta_twin(sqlite3* db, const char* key, const char* name, const char* artist, char* out, size_t cap) {
    char n[256];
    const char* t = n;
    sqlite3_stmt* st = NULL;
    uint32_t fam = sel_platform_of_name(key);
    int hits = 0;

    if (name[0] == '\0' || artist[0] == '\0') return 0;
    meta_norm(name, n, sizeof n);
    if (strncmp(t, "the ", 4) == 0) t += 4;
    if (sqlite3_prepare_v2(db, "SELECT key, artist FROM songs WHERE lower(replace(name, '_', ' ')) IN (?1, 'the ' || ?1) AND key <> ?2",
                           -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, t, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, key, -1, SQLITE_STATIC);
    while (hits < 2 && sqlite3_step(st) == SQLITE_ROW) {
        const char* k = (const char*)sqlite3_column_text(st, 0);

        if (k != NULL && sel_platform_of_name(k) == fam && same_words(artist, (const char*)sqlite3_column_text(st, 1)) && ++hits == 1) {
            snprintf(out, cap, "%s", strcmp(k, key) < 0 ? k : key);
        }
    }
    sqlite3_finalize(st);
    if (hits != 1) out[0] = '\0';
    return hits == 1;
}

/* I285n2e (design 4): the online key a saved file was linked to by sticker origin (index stickers_origin leads by value, key lookup is the PK). */
static int meta_origin(sqlite3* db, const char* key, char* out, size_t cap) {
    sqlite3_stmt* st = NULL;

    if (sqlite3_prepare_v2(db, "SELECT value FROM stickers WHERE key = ?1 AND name = 'origin' AND value <> '' AND value <> ?1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) snprintf(out, cap, "%s", (const char*)sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
    return out[0] != '\0';
}

int sel_meta_key(sqlite3* db, const char* key, char* out, size_t cap) {
    char src[64], path[1024], md5[64], name[256], artist[256];
    const char* colon;
    sqlite3_stmt* st = NULL;
    int route = SEL_META_OWN;

    if (cap == 0) return SEL_META_OWN;
    out[0] = '\0';
    if (sqlite3_prepare_v2(db, "SELECT meta_key, route FROM song_meta_key WHERE key = ?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(out, cap, "%s", (const char*)sqlite3_column_text(st, 0));
            route = sqlite3_column_int(st, 1);
        }
        sqlite3_finalize(st);
        if (out[0] != '\0') return route;
    }
    src[0] = path[0] = md5[0] = name[0] = artist[0] = '\0';
    if (sqlite3_prepare_v2(db, "SELECT source, path, COALESCE(md5, ''), COALESCE(name, ''), COALESCE(artist, '') FROM songs WHERE key = ?1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(src, sizeof src, "%s", (const char*)sqlite3_column_text(st, 0));
            snprintf(path, sizeof path, "%s", (const char*)sqlite3_column_text(st, 1));
            snprintf(md5, sizeof md5, "%s", (const char*)sqlite3_column_text(st, 2));
            snprintf(name, sizeof name, "%s", (const char*)sqlite3_column_text(st, 3));
            snprintf(artist, sizeof artist, "%s", (const char*)sqlite3_column_text(st, 4));
        }
        sqlite3_finalize(st);
    }
    if (path[0] == '\0' && (colon = strchr(key, ':')) != NULL && (size_t)(colon - key) < sizeof src) { /* a key with no row */
        snprintf(src, sizeof src, "%.*s", (int)(colon - key), key);
        snprintf(path, sizeof path, "%s", colon + 1);
    }
    if (sel_deepsid_key(db, src, path, md5, out, cap) != SEL_DEEPSID_NONE) {
        route = SEL_META_SID;
    } else if (meta_origin(db, key, out, cap)) {
        route = SEL_META_ORIGIN;
    } else if (md5[0] != '\0' && sqlite3_prepare_v2(db, "SELECT key FROM songs WHERE md5 = ?1 AND md5 <> '' ORDER BY (source = 'hvsc') DESC, (source = 'amp') DESC, key LIMIT 1",
                                                    -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, md5, -1, SQLITE_STATIC);
        if (sqlite3_step(st) == SQLITE_ROW) snprintf(out, cap, "%s", (const char*)sqlite3_column_text(st, 0));
        sqlite3_finalize(st);
        if (out[0] != '\0') route = SEL_META_HASH;
    }
    if (route == SEL_META_OWN && name[0] != '\0' && meta_twin(db, key, name, artist, out, cap)) route = SEL_META_TWIN;
    if (route == SEL_META_OWN) snprintf(out, cap, "%s", key);
    if (path[0] != '\0' && sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO song_meta_key(key, meta_key, route) VALUES(?1, ?2, ?3)", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 2, out, -1, SQLITE_STATIC);
        sqlite3_bind_int(st, 3, route);
        sqlite3_step(st);
        sqlite3_finalize(st);
    }
    return route;
}

/* I185: appends one "label\0value\0" pair to a panel list unless the value is absent, empty or "0"; the list
 * always ends in an empty label. Returns 1 when a row was added. */
static int panel_put(char* out, uint32_t cap, uint32_t* used, const char* label, const char* value) {
    size_t ll = strlen(label) + 1u, lv;
    if (value == NULL || value[0] == '\0' || strcmp(value, "0") == 0) return 0;
    lv = strlen(value) + 1u;
    if (*used + ll + lv + 1u > cap) return 0;
    memcpy(out + *used, label, ll);
    memcpy(out + *used + ll, value, lv);
    *used += (uint32_t)(ll + lv);
    out[*used] = '\0';
    return 1;
}

/* I192 (F24): appends one "label\0value\0" pair of the stats screen; unlike panel_put a zero is a value. */
static void stats_put(char* out, uint32_t cap, uint32_t* used, uint32_t* rows, const char* label, const char* value) {
    size_t ll = strlen(label) + 1u, lv;
    if (value == NULL) return;
    lv = strlen(value) + 1u;
    if (*used + ll + lv + 1u > cap) return;
    memcpy(out + *used, label, ll);
    memcpy(out + *used + ll, value, lv);
    *used += (uint32_t)(ll + lv);
    out[*used] = '\0';
    (*rows)++;
}

/* Runs `sql` (bind ?1 = period when non-NULL) and adds one row per result row: column 0 = label, column 1 = value. */
static void stats_rows(sqlite3* db, const char* sql, const char* period, char* out, uint32_t cap, uint32_t* used,
                       uint32_t* rows) {
    sqlite3_stmt* st = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) return;
    if (period != NULL) sqlite3_bind_text(st, 1, period, -1, SQLITE_STATIC);
    while (sqlite3_step(st) == SQLITE_ROW) {
        stats_put(out, cap, used, rows, (const char*)sqlite3_column_text(st, 0), (const char*)sqlite3_column_text(st, 1));
    }
    sqlite3_finalize(st);
}

#define STATS_HMS(col) "printf('%d:%02d:%02d', " col " / 1000 / 3600, " col " / 1000 % 3600 / 60, " col " / 1000 % 60)"

/* The stats screen text: every number comes out of the stats_* views (schema v4). Totals, then for the newest
 * three periods the plays and play time and the top two formats and artists. */
static int64_t stats_build(sqlite3* db, char* out, uint32_t cap) {
    sqlite3_stmt* st = NULL;
    uint32_t used = 0, rows = 0;
    char periods[3][8];
    int n = 0, i;
    out[0] = '\0';
    stats_rows(db, "SELECT 'Songs in library', songs FROM stats_totals UNION ALL SELECT 'Total plays', plays FROM stats_totals"
                   " UNION ALL SELECT 'Total play time', " STATS_HMS("play_ms") " FROM stats_totals",
               NULL, out, cap, &used, &rows);
    if (sqlite3_prepare_v2(db, "SELECT period FROM stats_periods ORDER BY period DESC LIMIT 3", -1, &st, NULL) == SQLITE_OK) {
        while (n < 3 && sqlite3_step(st) == SQLITE_ROW) {
            snprintf(periods[n++], sizeof periods[0], "%s", (const char*)sqlite3_column_text(st, 0));
        }
        sqlite3_finalize(st);
    }
    for (i = 0; i < n; i++) {
        stats_rows(db, "SELECT period || ' plays', plays || ' plays, ' || " STATS_HMS("play_ms")
                       " FROM stats_periods WHERE period = ?1",
                   periods[i], out, cap, &used, &rows);
        stats_rows(db, "SELECT period || ' format ' || rank, name || ' (' || plays || ')' FROM stats_top_formats"
                       " WHERE period = ?1 AND rank <= 2 ORDER BY rank",
                   periods[i], out, cap, &used, &rows);
        stats_rows(db, "SELECT period || ' artist ' || rank, name || ' (' || plays || ')' FROM stats_top_artists"
                       " WHERE period = ?1 AND rank <= 2 ORDER BY rank",
                   periods[i], out, cap, &used, &rows);
    }
    return rows;
}

static void user_counts(sqlite3* db, int32_t out[4]) {
    static const char* const tables[4] = {"history", "flags", "notes", "pending_push"};
    int i;
    for (i = 0; i < 4; i++) {
        sqlite3_stmt* st = NULL;
        char sql[48];
        snprintf(sql, sizeof sql, "SELECT COUNT(*) FROM %s", tables[i]);
        out[i] = 0;
        if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW) out[i] = sqlite3_column_int(st, 0);
            sqlite3_finalize(st);
        }
    }
}

/* RATING_SET: the ratings row, plus (SEL_RATING_QUEUE) the one pending "rating" push of the key. A rating that
 * came from the server (SEL_RATING_SERVER) never overwrites a local rating still waiting to be pushed. */
static int rating_set(sqlite3* db, const sel_user_op* op) {
    sqlite3_stmt* st = NULL;
    int rc;

    if (op->to == SEL_RATING_SERVER) {
        int waiting;
        rc = sqlite3_prepare_v2(db, "SELECT 1 FROM pending_push WHERE kind = 'rating' AND key = ?1", -1, &st, NULL);
        if (rc != SQLITE_OK) return rc;
        sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
        waiting = sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (waiting) return SQLITE_OK;
    }
    if (op->at <= 0) {
        rc = user_exec(db, "DELETE FROM ratings WHERE key = ?1", op, 0);
    } else {
        rc = sqlite3_prepare_v2(db,
                                "INSERT INTO ratings(key, rating, synced) VALUES(?1, ?2, ?3) "
                                "ON CONFLICT(key) DO UPDATE SET rating = excluded.rating, synced = excluded.synced",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_int64(st, 2, op->at);
            sqlite3_bind_int(st, 3, op->to == SEL_RATING_SERVER ? 1 : 0);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
    }
    if (rc == SQLITE_OK && op->to == SEL_RATING_QUEUE) {
        rc = user_exec(db, "DELETE FROM pending_push WHERE kind = 'rating' AND key = ?1", op, 0);
        st = NULL;
        if (rc == SQLITE_OK) {
            rc = sqlite3_prepare_v2(db,
                                    "INSERT INTO pending_push(kind, key, payload, created) VALUES('rating', ?1, ?2,"
                                    " CAST(strftime('%s', 'now') AS INTEGER))",
                                    -1, &st, NULL);
        }
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_int64(st, 2, op->at < 0 ? 0 : op->at);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
    }
    return rc;
}

/* I958: recounts the pending 'rating' pushes into lib->rating_pending_n. Called wherever a 'rating' row of pending_push is added or
 * removed, and once at open, so sel_library_rating_pending_count is a plain load for the UI thread. */
void sel_user_rating_pending_refresh(sel_library* lib) {
    sqlite3_stmt* st = NULL;
    unsigned n = 0;

    if (sqlite3_prepare_v2(lib->db, "SELECT COUNT(*) FROM pending_push WHERE kind = 'rating'", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) n = (unsigned)sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
    }
    __atomic_store_n(&lib->rating_pending_n, n, __ATOMIC_RELEASE);
}

uint32_t sel_library_rating_pending_count(sel_library* lib) {
    return lib != NULL ? __atomic_load_n(&lib->rating_pending_n, __ATOMIC_ACQUIRE) : 0u;
}

/* RATING_PENDING: "key\0stars\0" pairs in push order that fit, then "\0"; rows = all pending ratings. */
static int rating_pending(sqlite3* db, const sel_user_op* op, int64_t* rows) {
    const char* kind = op->name != NULL ? op->name : "rating"; /* I306: "like" lists the likes */
    sqlite3_stmt* st = NULL;
    uint32_t used = 0;
    int rc;

    sel_library_test_slow("SELECTA_LIB_PENDING_SLOW_MS"); /* I958 test knob: a slow pending read; the UI must not issue it */
    op->out[0] = '\0';
    *rows = 0;
    rc = sqlite3_prepare_v2(db, "SELECT key, COALESCE(payload, '0') FROM pending_push WHERE kind = ?1 ORDER BY id",
                            -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(st, 1, kind, -1, SQLITE_STATIC);
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char* k = (const char*)sqlite3_column_text(st, 0);
        const char* v = (const char*)sqlite3_column_text(st, 1);
        size_t lk = strlen(k) + 1u, lv = strlen(v) + 1u;

        (*rows)++;
        if (used + lk + lv + 1u <= op->out_cap) {
            memcpy(op->out + used, k, lk);
            memcpy(op->out + used + lk, v, lv);
            used += (uint32_t)(lk + lv);
            op->out[used] = '\0';
        }
    }
    sqlite3_finalize(st);
    return SQLITE_OK;
}

/* Appends one home line ("<tag> <text>\n") when it fits; counts it either way. */
static void home_put(const sel_user_op* op, uint32_t* used, int64_t* rows, const char* tag, const char* text) {
    size_t n = strlen(tag) + 1u + strlen(text) + 1u;
    (*rows)++;
    if (*used + n + 1u <= op->out_cap) {
        *used += (uint32_t)snprintf(op->out + *used, op->out_cap - *used, "%s %s\n", tag, text);
    }
}

/* Runs `sql` (display name, artist, key, is-album) and puts every row as an `S <key>\t<entry>` line; a row whose fourth
 * column is non-zero carries an album name as its key, marked with a leading @ (I191a, I311), followed by 0x1f and the
 * artist when there is one (I471). */
static int home_list(sqlite3* db, const sel_user_op* op, uint32_t* used, int64_t* rows, const char* sql) {
    sqlite3_stmt* st = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int64(st, 1, op->at > 0 ? op->at : 10);
    sqlite3_stmt* ids = NULL;
    if (sqlite3_prepare_v2(db, "SELECT id FROM albums WHERE name = ?1 AND COALESCE(artist, '') = COALESCE(?2, '') ORDER BY id LIMIT 1", -1, &ids, NULL) != SQLITE_OK) {
        ids = NULL; /* an old schema without albums: the tile keeps no id */
    }
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char* name = (const char*)sqlite3_column_text(st, 0);
        const char* artist = (const char*)sqlite3_column_text(st, 1);
        const char* key = (const char*)sqlite3_column_text(st, 2);
        int kind = sqlite3_column_int(st, 3), album = kind == 1; /* 1: an album, 2: a composer (I479) */
        char line[SEL_SONG_KEY_MAX + 2 + 256]; /* "@" + key + tab + "name" */
        int with_artist = artist != NULL && artist[0] != '\0'; /* I471/I482: a key carries its artist after 0x1f, album and song rows alike */
        size_t klen = key != NULL ? strlen(key) : 0u, alen = 0u;
        if (with_artist) {
            /* I486: the view takes "<key>\x1f<artist>" only while it fits SEL_SONG_KEY_MAX with its NUL, else the row loses its key.
             * The key is never cut; the artist is, on a UTF-8 boundary, to what room the key leaves. */
            size_t room = klen + 2u < SEL_SONG_KEY_MAX ? SEL_SONG_KEY_MAX - klen - 2u : 0u;
            alen = strlen(artist);
            if (alen > room) {
                alen = room;
                while (alen > 0u && ((unsigned char)artist[alen] & 0xC0u) == 0x80u) alen--;
            }
            with_artist = alen > 0u;
        }
        char idtag[16] = "", fmt[16] = "", fmttag[24] = "", idkey[24] = "";
        if (album && ids != NULL) { /* I678h2: the album tile carries albums.id after 0x1e so the UI opens the page by id, never by name */
            sqlite3_reset(ids);
            sqlite3_bind_text(ids, 1, key, -1, SQLITE_STATIC);
            sqlite3_bind_text(ids, 2, artist, -1, SQLITE_STATIC);
            if (sqlite3_step(ids) == SQLITE_ROW) {
                snprintf(idtag, sizeof idtag, "\x1e%lld", (long long)sqlite3_column_int64(ids, 0));
                snprintf(idkey, sizeof idkey, "%lld", (long long)sqlite3_column_int64(ids, 0));
            }
        }
        /* I691c: an album or composer tile ends its key with 0x1d and the majority format of its songs (platform cover). */
        if (album && idkey[0] != '\0') sel_db_majority_format_cached(db, SEL_LIB_ITEM_ALBUM, idkey, fmt, sizeof fmt);
        if (kind == 2) sel_db_majority_format_cached(db, SEL_LIB_ITEM_COMPOSER, key != NULL ? key : "", fmt, sizeof fmt);
        if (fmt[0] != '\0') snprintf(fmttag, sizeof fmttag, "\x1d%s", fmt);
        size_t at = (size_t)snprintf(line, sizeof line, "%s%s%s%.*s%s%s\t", album ? "@" : kind == 2 ? "&" : "", key != NULL ? key : "", with_artist ? "\x1f" : "",
                                     (int)alen, with_artist ? artist : "", idtag, fmttag);
        if (at >= sizeof line) at = sizeof line - 1u;
        /* I485: the entry text is the name alone; the artist travels in the key after 0x1f and the tile draws it on its own line. */
        snprintf(line + at, sizeof line - at, "%s", name);
        home_put(op, used, rows, "S", line);
    }
    sqlite3_finalize(ids);
    sqlite3_finalize(st);
    return SQLITE_OK;
}


/* The chip of the home_text call in progress (the worker runs one request at a time). */
static uint32_t home_chip_now;

typedef struct home_item_sink {
    sqlite3* db;
    const sel_user_op* op;
    uint32_t* used;
    int64_t* rows;
} home_item_sink;

/* One `I` line: `I #<kind>:<key>[\x1f<artist>]\t<name>`; the view parses it into a row with item_kind set. */
static void home_item_line(void* ctx, uint32_t kind, const char* key, const char* name, const char* sub) {
    home_item_sink* k = ctx;
    char line[SEL_SONG_KEY_MAX + 2 + 256];
    if (kind == SEL_HOME_ITEM_SONG) { /* a single-song card: the song line the song shelves use, key then tab then name */
        snprintf(line, sizeof line, "%.*s\t%.200s", SEL_SONG_KEY_MAX - 1, key, name);
        home_put(k->op, k->used, k->rows, "S", line);
        return;
    }
    /* I691c/I947: an album, composer or playlist card ends its key with 0x1d and the majority format of its songs (platform cover), as the
     * album and composer tiles of the song shelves do; the key is the item key (album id, canon, playlist id) the list builder uses. */
    char fmt[16] = "";
    if (kind == SEL_LIB_ITEM_ALBUM || kind == SEL_LIB_ITEM_COMPOSER || kind == SEL_LIB_ITEM_PLAYLIST) {
        sel_db_majority_format_cached(k->db, kind, key, fmt, sizeof fmt);
    }
    snprintf(line, sizeof line, "#%u:%.*s%s%.*s%s%s\t%.200s", (unsigned)kind, 90, key, sub[0] != '\0' ? "\x1f" : "", 90, sub,
             fmt[0] != '\0' ? "\x1d" : "", fmt, name);
    home_put(k->op, k->used, k->rows, "S", line);
}

/* A heading and the item lines of one shelf; no rows: no heading (an empty shelf is not shown). Item shelves are counted by the
 * caller through the `I` lines the view parser sees. */
static int home_items(sqlite3* db, const sel_user_op* op, uint32_t* used, int64_t* rows, uint32_t shelf, const char* tag, const char* heading,
                      uint32_t limit) {
    home_item_sink k;
    uint32_t mark = *used;
    int64_t rmark = *rows;
    int n;
    k.db = db;
    k.op = op;
    k.used = used;
    k.rows = rows;
    home_put(op, used, rows, tag, heading);
    n = sel_home_items(db, shelf, home_chip_now, limit, home_item_line, &k);
    if (n < 0) return n;
    if (n == 0) { /* drop the heading just written */
        *used = mark;
        *rows = rmark;
        op->out[mark] = '\0';
    }
    return SQLITE_OK;
}

#define HOME_FILL_FROM \
    " FROM songs WHERE key NOT IN (SELECT key FROM history) AND added < CAST(strftime('%%s', 'now') AS INTEGER) - 604800"

/* I191: the home view text. */
static int home_text(sqlite3* db, const sel_user_op* op, int64_t* rows) {
    uint32_t used = 0;
    sqlite3_stmt* st = NULL;
    int rc;
    long fresh = 0;
    int fill;
    char tagged[80];
    char fam_s[600], fam_n[600], q[2600];

    home_chip_now = op->chip < SEL_HOME_CHIPS ? op->chip : SEL_HOME_CHIP_ALL;
    sel_home_chip_sql(home_chip_now, "s.format", fam_s, sizeof fam_s); /* songs aliased s */
    sel_home_chip_sql(home_chip_now, "format", fam_n, sizeof fam_n);   /* songs unaliased */

    op->out[0] = '\0';
    *rows = 0;
    /* I678j: Quick access leads Home (design doc section 11): up to 8 items, Liked Songs pinned first, then the newest by the Recents
     * order across all kinds (sel_home_items, the sidebar's source). */
    rc = home_items(db, op, &used, rows, SEL_HOME_QUICK, "Q", "Quick access", 8);
    if (rc != SQLITE_OK) return rc;
    /* The shelves follow design doc section 11: Recently Played (items), Jump Back In, Your Albums, Your Composers, Your Playlists,
     * New This Week, More Like <artist>. The chip filters every shelf but Quick access. */
    {
        uint32_t lim = op->at > 0 ? (uint32_t)op->at : 10u;
        rc = home_items(db, op, &used, rows, SEL_HOME_RECENT, "H", "Recently Played", lim);
        if (rc != SQLITE_OK) return rc;
    }
    /* I311: Jump back in lists every song with a skipped play and no finished play: as its album when the song has
     * one (one entry per album), as the song itself otherwise. */
    home_put(op, &used, rows, "H", "Jump Back In");
    snprintf(q, sizeof q,
                   "SELECT CASE WHEN a THEN album ELSE COALESCE(name, key) END, artist, CASE WHEN a THEN album ELSE key END, a,"
                   " MAX(last) AS recent FROM ("
                   "SELECT h.key AS key, s.name AS name, s.artist AS artist, s.album AS album,"
                   " (s.album IS NOT NULL AND s.album <> '') AS a, MAX(h.played_at) AS last"
                   " FROM history h LEFT JOIN songs s ON s.key = h.key WHERE h.skipped = 1"
                   " AND (s.key IS NOT NULL OR substr(h.key, 1, 6) <> 'local:') AND (%s)"
                   " AND NOT EXISTS (SELECT 1 FROM history f WHERE f.key = h.key AND f.skipped = 0) GROUP BY h.key)"
                   " GROUP BY CASE WHEN a THEN album || char(31) || COALESCE(artist, '') ELSE key END ORDER BY recent DESC, 3, 2 LIMIT ?1",
             fam_s);
    rc = home_list(db, op, &used, rows, q);
    if (rc != SQLITE_OK) return rc;
    {
        uint32_t lim = op->at > 0 ? (uint32_t)op->at : 10u;
        rc = home_items(db, op, &used, rows, SEL_HOME_ALBUMS, "H", "Your Albums", lim);
        if (rc != SQLITE_OK) return rc;
        rc = home_items(db, op, &used, rows, SEL_HOME_COMPOSERS, "H", "Your Composers", lim);
        if (rc != SQLITE_OK) return rc;
        rc = home_items(db, op, &used, rows, SEL_HOME_PLAYLISTS, "H", "Your Playlists", lim);
        if (rc != SQLITE_OK) return rc;
    }
    /* I311: New this week lists the songs added to the library in the last 7 days, newest first, then the Modland
     * count line when one is stored. */
    home_put(op, &used, rows, "H", "New This Week");
    snprintf(q, sizeof q,
             "SELECT COALESCE(name, key), artist, key, 0 FROM songs WHERE added >= CAST(strftime('%%s', 'now') AS INTEGER) - 604800"
             " AND (%s) ORDER BY added DESC, key LIMIT ?1",
             fam_n);
    rc = home_list(db, op, &used, rows, q);
    if (rc != SQLITE_OK) return rc;
    rc = sqlite3_prepare_v2(db, "SELECT value FROM meta WHERE key = 'modland.new_this_week'", -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    if (sqlite3_step(st) == SQLITE_ROW) {
        const char* v = (const char*)sqlite3_column_text(st, 0);
        fresh = v != NULL ? atol(v) : 0;
    }
    sqlite3_finalize(st);
    if (fresh > 0) {
        snprintf(tagged, sizeof tagged, "%ld %ld new songs on Modland", fresh, fresh);
        home_put(op, &used, rows, "C", tagged);
    }
    /* More Like <artist>: the artist of the most recent play that has a genre, and the songs of other artists in that genre (the similar-songs
     * rule of similar.c: genre match, case-insensitive, an empty genre never matches). No such song: no heading, so no empty shelf. */
    {
        char heading[160], artist[96];
        snprintf(q, sizeof q,
                 "SELECT s.artist, lower(s.genre) FROM history h JOIN songs s ON s.key = h.key WHERE COALESCE(s.artist, '') <> ''"
                 " AND COALESCE(s.genre, '') <> '' ORDER BY h.played_at DESC, h.key LIMIT 1");
        rc = sqlite3_prepare_v2(db, q, -1, &st, NULL);
        if (rc != SQLITE_OK) return rc;
        fill = 0;
        artist[0] = '\0';
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(artist, sizeof artist, "%s", (const char*)sqlite3_column_text(st, 0));
            snprintf(heading, sizeof heading, "More Like %s", artist);
            snprintf(q, sizeof q,
                     "SELECT COALESCE(name, key), artist, key, 0 FROM songs WHERE lower(genre) = ?2 AND artist IS NOT ?3 AND (%s)"
                     " ORDER BY added DESC, key LIMIT ?1",
                     fam_n);
            fill = 1;
        }
        if (fill) {
            sqlite3_stmt* ml = NULL;
            uint32_t mark = used;
            int64_t rmark = *rows;
            home_put(op, &used, rows, "H", heading);
            rc = sqlite3_prepare_v2(db, q, -1, &ml, NULL);
            if (rc == SQLITE_OK) {
                int64_t before = *rows;
                sqlite3_bind_int64(ml, 1, op->at > 0 ? op->at : 10);
                sqlite3_bind_text(ml, 2, (const char*)sqlite3_column_text(st, 1), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(ml, 3, artist, -1, SQLITE_TRANSIENT);
                while (sqlite3_step(ml) == SQLITE_ROW) {
                    char line[SEL_SONG_KEY_MAX + 2 + 256];
                    const char* ar = (const char*)sqlite3_column_text(ml, 1);
                    snprintf(line, sizeof line, "%s%s%s\t%s", (const char*)sqlite3_column_text(ml, 2), ar != NULL && ar[0] != '\0' ? "\x1f" : "",
                             ar != NULL ? ar : "", (const char*)sqlite3_column_text(ml, 0));
                    home_put(op, &used, rows, "S", line);
                }
                sqlite3_finalize(ml);
                if (*rows == before) { /* no row: drop the heading */
                    used = mark;
                    *rows = rmark;
                    op->out[mark] = '\0';
                }
            }
        }
        sqlite3_finalize(st);
        st = NULL;
        if (rc != SQLITE_OK) return rc;
    }
    /* I370 (DUI-P4-2): a small library leaves the shelves above nearly empty, so the library fills Home: the newest
     * songs that were never played and are not on New this week, under their own heading. No such song: no heading, so no empty shelf. */
    snprintf(q, sizeof q, "SELECT EXISTS(SELECT 1" HOME_FILL_FROM " AND (%s))", fam_n);
    rc = sqlite3_prepare_v2(db, q, -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    fill = sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) != 0;
    sqlite3_finalize(st);
    st = NULL;
    if (fill) {
        home_put(op, &used, rows, "H", "From your library");
        snprintf(q, sizeof q, "SELECT COALESCE(name, key), artist, key, 0" HOME_FILL_FROM " AND (%s) ORDER BY added DESC, key LIMIT ?1", fam_n);
        rc = home_list(db, op, &used, rows, q);
        if (rc != SQLITE_OK) return rc;
    }
    return SQLITE_OK;
}

void sel_library_user(sel_library* lib, const sel_user_op* in, sel_message* reply) {
    sel_user_op canon;
    char kbuf[SEL_SONG_KEY_MAX];
    const sel_user_op* op = in;
    int rc = SQLITE_MISUSE;
    int found = 0;
    int64_t rows = -1;
    int32_t counts[4] = {0, 0, 0, 0};
    int have_counts = 0;
    int i;

    /* I211: every row of history, liked, kept, ratings, cues, notes, flags, stickers and loudness is stored under
     * the canonical song key, whatever form the caller passes (a plain local path or the key). */
    if (in->key != NULL && in->key[0] != '\0' && !(in->op >= SEL_USER_FOLDER_ADD && in->op <= SEL_USER_FOLDER_TREE) &&
        sel_song_key_of(in->key, kbuf, sizeof kbuf)) {
        canon = *in;
        canon.key = kbuf;
        op = &canon;
    }
    if (op->op >= SEL_USER_FOLDER_ADD && op->op <= SEL_USER_FOLDER_TREE) {
        rc = sel_folder_exec(lib->db, op, &rows, counts);
        have_counts = op->op == SEL_USER_FOLDER_COUNTS;
    } else if (op->op == SEL_USER_COUNTS) {
        user_counts(lib->db, counts);
        have_counts = 1;
        rc = SQLITE_OK;
    } else if (op->op == SEL_USER_HOME && op->out != NULL && op->out_cap > 0) {
        sqlite3_exec(lib->db, "SAVEPOINT home_fmt", NULL, NULL, NULL); /* MAC-ALBUMS-SLOW: the tiles' item_formats writes, one commit (items.c) */
        rc = home_text(lib->db, op, &rows);
        sel_library_cache_release(lib, "RELEASE home_fmt");
    } else if (op->op == SEL_USER_RATING_PENDING && op->out != NULL && op->out_cap > 0) {
        rc = rating_pending(lib->db, op, &rows);
    } else if (op->op == SEL_USER_FLAG_EXPORT && op->name != NULL) {
        rows = 0;
        rc = flags_export(lib->db, op->name, &rows);
    } else if (op->op == SEL_USER_STATS && op->out != NULL && op->out_cap > 0) {
        rows = stats_build(lib->db, op->out, op->out_cap);
        rc = SQLITE_OK;
    } else if (op->op == SEL_USER_TOP_PLAYED && op->out != NULL && op->out_cap > 1) { /* keyless: above the key guard below */
        sqlite3_stmt* st = NULL;
        uint32_t used = 0;
        rows = 0; /* reply [2] = keys */
        rc = sqlite3_prepare_v2(lib->db,
                                "SELECT key FROM history WHERE skipped = 0 GROUP BY key ORDER BY COUNT(*) DESC, "
                                "MAX(played_at) DESC, key LIMIT ?1",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_int64(st, 1, op->at);
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char* k = (const char*)sqlite3_column_text(st, 0);
                size_t len = k != NULL ? strlen(k) : 0;
                if (len == 0 || used + len + 2u > op->out_cap) continue;
                memcpy(op->out + used, k, len + 1u);
                used += (uint32_t)len + 1u;
                rows++;
            }
            sqlite3_finalize(st);
        }
        op->out[used] = '\0';
    } else if (((op->op == SEL_USER_STICKER_BATCH && op->name != NULL) || op->op == SEL_USER_RATING_BATCH) && op->value != NULL && op->out != NULL && op->out_cap > 0) {
        sqlite3_stmt* st = NULL;
        const char* k;
        uint32_t used = 0;
        int rating = op->op == SEL_USER_RATING_BATCH; /* I1388L: the same batch over the ratings table */
        op->out[0] = '\0';
        rows = 0;
        rc = sqlite3_prepare_v2(lib->db, rating ? "SELECT rating FROM ratings WHERE key = ?1" : "SELECT value FROM stickers WHERE key = ?1 AND name = ?2", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            if (!rating) sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
            for (k = op->value; *k != '\0'; k += strlen(k) + 1u) {
                const unsigned char* v = NULL;
                char ck[SEL_SONG_KEY_MAX];
                size_t lv;
                sqlite3_reset(st);
                if (sel_song_key_of(k, ck, sizeof ck)) { /* the canonical key, as every other sticker op (I211) */
                    sqlite3_bind_text(st, 1, ck, -1, SQLITE_STATIC);
                    if (sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_text(st, 0);
                }
                lv = v != NULL ? strlen((const char*)v) : 0u;
                if (used + lv + 1u > op->out_cap) break;
                if (lv > 0) memcpy(op->out + used, v, lv);
                op->out[used + lv] = '\0';
                used += (uint32_t)(lv + 1u);
                rows++;
            }
            sqlite3_finalize(st);
            rc = SQLITE_OK;
            found = 1;
        }
    } else if (op->key == NULL || op->key[0] == '\0') {
        /* rc stays SQLITE_MISUSE */
    } else if (op->op == SEL_USER_NOTE) {
        rc = note_set(lib->db, op->key, op->value);
    } else if (op->op == SEL_USER_TAG_EDIT && op->name != NULL) {
        rc = tag_edit(lib->db, op->key, op->name, op->value);
    } else if (op->op == SEL_USER_FLAG && op->name != NULL && strcmp(op->name, "wrong") == 0) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db,
                                "INSERT INTO flags(key, wrong, note) VALUES(?1, 1, ?2) "
                                "ON CONFLICT(key) DO UPDATE SET wrong = 1, note = excluded.note", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, op->value != NULL ? op->value : "", -1, SQLITE_STATIC);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
        rows = flag_rows(lib->db);
    } else if (op->op == SEL_USER_FLAG && op->name != NULL && strcmp(op->name, "skip") == 0) {
        rc = user_exec(lib->db, "INSERT INTO flags(key, skip) VALUES(?1, 1) ON CONFLICT(key) DO UPDATE SET skip = 1", op, 0);
        rows = flag_rows(lib->db);
    } else if (op->op == SEL_USER_FLAG_SKIPPED) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "SELECT 1 FROM flags WHERE key = ?1 AND skip = 1", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            found = sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_DUP_HIDDEN) {
        sqlite3_stmt* st = NULL;
        rc = SQLITE_OK;
        if (lib->hide_dups) rc = sqlite3_prepare_v2(lib->db, "SELECT 1 FROM songs WHERE key = ?1 AND dup_of IS NOT NULL", -1, &st, NULL);
        if (st != NULL) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            found = sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_HISTORY) {
        rc = user_exec(lib->db, "INSERT INTO history(key, played_at, skipped, duration_ms, format)"
                         " VALUES(?1, ?2, ?3, ?4, COALESCE((SELECT format FROM songs WHERE key = ?1), ?5))", op, 1);
    } else if (op->op == SEL_USER_LIKE) {
        sel_library_test_slow("SELECTA_LIB_WRITE_SLOW_MS"); /* I906f test knob: a library write on a busy worker */
        rc = user_exec(lib->db, "INSERT INTO ratings(key, rating, synced) VALUES(?1, 5, 0) ON CONFLICT(key) DO UPDATE SET rating = 5, synced = 0", op, 0); /* I1432: a like is 5 stars, pushed to DEViLBOX like any rating change */
    } else if (op->op == SEL_USER_UNLIKE) {
        rc = user_exec(lib->db, "DELETE FROM ratings WHERE key = ?1 AND rating >= 4", op, 0);
    } else if (op->op == SEL_USER_LIKE_GET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "SELECT 1 FROM ratings WHERE key = ?1 AND rating >= 4", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            found = sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_KEPT_GET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db,
                                "SELECT 1 FROM kept WHERE key = ?1 UNION ALL SELECT 1 FROM ratings WHERE key = ?1 AND rating >= 4 LIMIT 1", -1,
                                &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            found = sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_UNKEEP) {
        rc = user_exec(lib->db, "DELETE FROM kept WHERE key = ?1", op, 0);
    } else if (op->op == SEL_USER_KEEP) {
        rc = user_exec(lib->db, "INSERT OR REPLACE INTO kept(key, at) VALUES(?1, ?2)", op, 2);
    } else if (op->op == SEL_USER_STICKER_SET && op->name != NULL && op->value != NULL) {
        rc = user_exec(lib->db, "INSERT OR REPLACE INTO stickers(key, name, value) VALUES(?1, ?2, ?3)", op, 3);
        if (rc == SQLITE_OK && strcmp(op->name, "origin") == 0) rc = user_exec(lib->db, "DELETE FROM song_meta_key WHERE key = ?1", op, 0); /* I285n2g: the meta route follows the link */
    } else if (op->op == SEL_USER_STICKER_GET && op->name != NULL && op->out != NULL && op->out_cap > 0) {
        sqlite3_stmt* st = NULL;
        op->out[0] = '\0';
        rc = sqlite3_prepare_v2(lib->db, "SELECT value FROM stickers WHERE key = ?1 AND name = ?2", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW) {
                const unsigned char* v = sqlite3_column_text(st, 0);
                if (v != NULL) {
                    snprintf(op->out, op->out_cap, "%s", (const char*)v);
                    found = 1;
                }
            }
            sqlite3_finalize(st);
            rc = SQLITE_OK;
        }
    } else if (op->op == SEL_USER_STICKER_DEL && op->name != NULL) {
        rc = user_exec(lib->db, "DELETE FROM stickers WHERE key = ?1 AND name = ?2", op, 4);
        found = rc == SQLITE_OK && sqlite3_changes(lib->db) > 0;
        if (found && strcmp(op->name, "origin") == 0) rc = user_exec(lib->db, "DELETE FROM song_meta_key WHERE key = ?1", op, 0); /* I285n2g */
    } else if (op->op == SEL_USER_STICKER_LIST && op->out != NULL && op->out_cap > 0) {
        sqlite3_stmt* st = NULL;
        uint32_t used = 0;
        op->out[0] = '\0';
        rows = 0;
        rc = sqlite3_prepare_v2(lib->db, "SELECT name, COALESCE(value, '') FROM stickers WHERE key = ?1 ORDER BY name",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char* n = (const char*)sqlite3_column_text(st, 0);
                const char* v = (const char*)sqlite3_column_text(st, 1);
                size_t ln = strlen(n) + 1u, lv = strlen(v) + 1u;
                rows++;
                if (used + ln + lv + 1u <= op->out_cap) { /* +1: the final empty name ends the list */
                    memcpy(op->out + used, n, ln);
                    memcpy(op->out + used + ln, v, lv);
                    used += (uint32_t)(ln + lv);
                    op->out[used] = '\0';
                }
            }
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_PANEL && op->out != NULL && op->out_cap > 0) {
        /* I185: the catalogue rows of the module info panel, in display order; absent data adds no row. */
        sel_library_test_slow("SELECTA_LIB_PANEL_SLOW_MS"); /* I906d test knob: the song panel read on a busy worker */
        static const char* const labels[] = {"STIL note", "STIL title", "STIL author", "Composer", "Release", "Year", "Genre", "Rating", "Play count"};
        sqlite3_stmt* st = NULL;
        uint32_t used = 0;
        op->out[0] = '\0';
        rows = 0;
        rc = sqlite3_prepare_v2(
            lib->db,
            "SELECT (SELECT value FROM stickers WHERE key = ?2 AND name = 'stil.comment'),"
            " (SELECT value FROM stickers WHERE key = ?2 AND name = 'stil.title'),"
            " (SELECT value FROM stickers WHERE key = ?2 AND name = 'stil.artist')," /* I434f: the original tune's title and composer */
            " (SELECT group_concat(display, ', ') FROM (SELECT display FROM song_composers WHERE song_key = ?1"
            "  ORDER BY display)),"
            " s.album, s.year, s.genre, (SELECT rating FROM ratings WHERE key = ?1),"
            " (SELECT COUNT(*) FROM history WHERE key = ?1 AND skipped = 0)," /* I1474: no Liked row, the Rating row already says it */
            " (SELECT value FROM stickers WHERE key = ?1 AND name = 'origin')" /* I285n2h: the online key a saved file came from */
            " FROM (SELECT ?1 AS k) q LEFT JOIN songs s ON s.key = q.k",
            -1, &st, NULL);
        if (rc == SQLITE_OK) {
            char stil_key[1100];
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sel_stil_owner_key(op->key, stil_key, sizeof stil_key);
            sqlite3_bind_text(st, 2, stil_key, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW) {
                int c;
                for (c = 0; c < 9; c++) {
                    rows += (int64_t)panel_put(op->out, op->out_cap, &used, labels[c],
                                               (const char*)sqlite3_column_text(st, c));
                }
                { /* I285n2h (design D2): one "Online Link" row with the origin's public URL; the UIs open https rows */
                    const char* origin = (const char*)sqlite3_column_text(st, 9);
                    char url[1024];
                    /* I1553: a song with no origin sticker (played straight from its source) links its own page */
                    /* a local song's url is its file path, never an Online Link: public http(s) pages only */
                    if (((origin != NULL && sel_song_url_of_key(origin, url, sizeof url)) || sel_song_url_of_key(op->key, url, sizeof url)) &&
                        strncmp(url, "http", 4) == 0) {
                        rows += (int64_t)panel_put(op->out, op->out_cap, &used, "Online Link", url);
                    }
                }
            }
            sqlite3_finalize(st);
        }
        if (rc == SQLITE_OK) { /* I774n R9: the UADE bake sections (Credits, Other Sources, Found In) of the song's uade_key, after the catalogue rows */
            sqlite3_stmt* uk = NULL;
            if (sqlite3_prepare_v2(lib->db, "SELECT uade_key FROM songs WHERE key = ?1 AND uade_key IS NOT NULL", -1, &uk, NULL) == SQLITE_OK) {
                sqlite3_bind_text(uk, 1, op->key, -1, SQLITE_STATIC);
                if (sqlite3_step(uk) == SQLITE_ROW) {
                    static sel_uim_si_input si; /* the worker is one thread; the struct is ~4 KB */
                    if (sel_uadesong_load(lib->uade_dir, (const char*)sqlite3_column_text(uk, 0), &si)) {
                        rows += (int64_t)sel_uim_si_panel_put(&si, op->out, op->out_cap, &used);
                    }
                }
                sqlite3_finalize(uk);
            }
        }
    } else if (op->op == SEL_USER_CUE_SET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "INSERT OR REPLACE INTO cues(key, idx, pos_ms, label) VALUES(?1, ?2, ?3, ?4)",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_int64(st, 2, op->at);
            sqlite3_bind_int(st, 3, op->duration_ms);
            if (op->name != NULL) sqlite3_bind_text(st, 4, op->name, -1, SQLITE_STATIC);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_CUE_GET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "SELECT pos_ms FROM cues WHERE key = ?1 AND idx = ?2", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_int64(st, 2, op->at);
            if (sqlite3_step(st) == SQLITE_ROW) {
                rows = sqlite3_column_int64(st, 0);
                found = 1;
            }
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_LOUDNESS_SET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db,
                                op->to ? "UPDATE songs SET loudness_gain = ?2, loudness_prov = 1 WHERE key = ?1"
                                         " AND (loudness_gain IS NULL OR loudness_prov = 1)"
                                       : "UPDATE songs SET loudness_gain = ?2, loudness_prov = 0 WHERE key = ?1",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_int64(st, 2, op->at);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
        if (rc == SQLITE_OK && sqlite3_changes(lib->db) == 0) {
            st = NULL;
            rc = sqlite3_prepare_v2(lib->db,
                                    op->to ? "INSERT OR IGNORE INTO songs(key, source, path, loudness_gain, loudness_prov)"
                                             " VALUES(?1, 'local', ?3, ?2, 1)"
                                           : "INSERT INTO songs(key, source, path, loudness_gain) VALUES(?1, 'local', ?3, ?2)",
                                    -1, &st, NULL);
            if (rc == SQLITE_OK) {
                sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
                sqlite3_bind_int64(st, 2, op->at);
                sqlite3_bind_text(st, 3, op->value != NULL ? op->value : op->key, -1, SQLITE_STATIC);
                rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
                sqlite3_finalize(st);
            }
        }
    } else if (op->op == SEL_USER_RATING_SET) {
        sel_library_test_slow("SELECTA_LIB_WRITE_SLOW_MS");
        rc = rating_set(lib->db, op);
    } else if (op->op == SEL_USER_RATING_GET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "SELECT rating FROM ratings WHERE key = ?1", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW) {
                rows = sqlite3_column_int64(st, 0);
                found = 1;
            }
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_RATING_DONE) {
        rc = user_exec(lib->db, "DELETE FROM pending_push WHERE kind = 'rating' AND key = ?1", op, 0);
        if (rc == SQLITE_OK) rc = user_exec(lib->db, "UPDATE ratings SET synced = 1 WHERE key = ?1", op, 0);
    } else if (op->op == SEL_USER_LIKE_DONE) {
        rc = user_exec(lib->db, "DELETE FROM pending_push WHERE kind = 'like' AND key = ?1", op, 0);
    } else if (op->op == SEL_USER_LIKE_QUEUE) {
        sqlite3_stmt* st = NULL;
        rc = user_exec(lib->db, "DELETE FROM pending_push WHERE kind = 'like' AND key = ?1", op, 0);
        if (rc == SQLITE_OK) {
            rc = sqlite3_prepare_v2(lib->db,
                                    "INSERT INTO pending_push(kind, key, payload, created) VALUES('like', ?1, ?2,"
                                    " CAST(strftime('%s', 'now') AS INTEGER))",
                                    -1, &st, NULL);
        }
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, op->value, -1, SQLITE_STATIC);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
            sqlite3_finalize(st);
        }
    } else if (op->op == SEL_USER_META_FILL) {
        /* I1314a: a field is written only while the row's value is NULL, "" (text) or <= 0 (length). The scan stores the file name
         * as the title of a song it could not describe, so that placeholder also counts as empty (SEL_SONG_NAME_PLACEHOLDER).
         * I1314a2: a field the user set by a tag edit (sticker "tag.<col>") is never filled, even when the edited title equals the
         * file name, and a title equal to the stored one is no change. The fields to fill are read first: a row with nothing to
         * fill (every song played again) runs no write transaction, so the commit hook does not move library_serial and no view
         * re-reads. A filled artist gets its composer row the way a scan's author tag does (sel_library_tag_composer). */
#define META_FILL_TAG_FREE(col) "NOT EXISTS (SELECT 1 FROM stickers WHERE key = ?1 AND name = 'tag." col "')"
#define META_FILL_NAME "(?2 IS NOT NULL AND ?2 IS NOT name AND " SEL_SONG_NAME_PLACEHOLDER("name", "path") " AND " META_FILL_TAG_FREE("name") ")"
#define META_FILL_ARTIST "(?3 IS NOT NULL AND COALESCE(artist, '') = '' AND " META_FILL_TAG_FREE("artist") ")"
#define META_FILL_LENGTH "(?4 IS NOT NULL AND COALESCE(duration_ms, 0) <= 0)"
        /* I1443: the group (album) and year of a SID file's released field fill the same way */
#define META_FILL_ALBUM "(?5 IS NOT NULL AND COALESCE(album, '') = '' AND " META_FILL_TAG_FREE("album") ")"
#define META_FILL_YEAR "(?6 IS NOT NULL AND COALESCE(year, 0) <= 0 AND " META_FILL_TAG_FREE("year") ")"
        sqlite3_stmt* st = NULL;
        int fill_name = 0;
        int fill_artist = 0;
        int fill_length = 0;
        int fill_album = 0;
        int fill_year = 0;
        rc = SQLITE_OK;
        /* YTTITLE-D4F7: an online site song played without a pin (pasted link, playlist entry, history replay) had no songs row, so
         * the fill found nothing and every list showed the id of its key. op->to creates the row first, unless a saved local file
         * owns that online key (sticker origin, the scan.c re-pin guard). */
        if (op->to) {
            rc = sqlite3_prepare_v2(lib->db,
                                    "INSERT OR IGNORE INTO songs(key, source, path, added) SELECT ?1, substr(?1, 1, instr(?1, ':') - 1),"
                                    " substr(?1, instr(?1, ':') + 1), CAST(strftime('%s', 'now') AS INTEGER) WHERE instr(?1, ':') > 1 AND"
                                    " NOT EXISTS (SELECT 1 FROM stickers WHERE name = 'origin' AND value = ?1 AND key <> ?1)",
                                    -1, &st, NULL);
            if (rc == SQLITE_OK) {
                sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
                rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
                sqlite3_finalize(st);
                st = NULL;
            }
        }
        if (rc == SQLITE_OK)
            rc = sqlite3_prepare_v2(lib->db,
                                "SELECT " META_FILL_NAME ", " META_FILL_ARTIST ", " META_FILL_LENGTH ", " META_FILL_ALBUM ", " META_FILL_YEAR
                                " FROM songs WHERE key = ?1",
                                -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            if (op->name != NULL && op->name[0] != '\0') sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
            if (op->value != NULL && op->value[0] != '\0') sqlite3_bind_text(st, 3, op->value, -1, SQLITE_STATIC);
            if (op->duration_ms > 0) sqlite3_bind_int64(st, 4, op->duration_ms);
            if (op->album != NULL && op->album[0] != '\0') sqlite3_bind_text(st, 5, op->album, -1, SQLITE_STATIC);
            if (op->year > 0) sqlite3_bind_int(st, 6, op->year);
            if (sqlite3_step(st) == SQLITE_ROW) {
                fill_name = sqlite3_column_int(st, 0);
                fill_artist = sqlite3_column_int(st, 1);
                fill_length = sqlite3_column_int(st, 2);
                fill_album = sqlite3_column_int(st, 3);
                fill_year = sqlite3_column_int(st, 4);
            }
            sqlite3_finalize(st);
            st = NULL;
        }
#undef META_FILL_TAG_FREE
#undef META_FILL_NAME
#undef META_FILL_ARTIST
#undef META_FILL_LENGTH
#undef META_FILL_ALBUM
#undef META_FILL_YEAR
        if (rc == SQLITE_OK && (fill_name || fill_artist || fill_length || fill_album || fill_year)) {
            rc = sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL);
            if (rc == SQLITE_OK) {
                rc = sqlite3_prepare_v2(lib->db,
                                        "UPDATE songs SET name = CASE WHEN ?5 THEN ?2 ELSE name END, artist = CASE WHEN ?6 THEN ?3 ELSE artist END,"
                                        " duration_ms = CASE WHEN ?7 THEN ?4 ELSE duration_ms END, album = CASE WHEN ?8 THEN ?10 ELSE album END,"
                                        " year = CASE WHEN ?9 THEN ?11 ELSE year END WHERE key = ?1",
                                        -1, &st, NULL);
            }
            if (rc == SQLITE_OK) {
                sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
                if (fill_name) sqlite3_bind_text(st, 2, op->name, -1, SQLITE_STATIC);
                if (fill_artist) sqlite3_bind_text(st, 3, op->value, -1, SQLITE_STATIC);
                if (fill_length) sqlite3_bind_int64(st, 4, op->duration_ms);
                sqlite3_bind_int(st, 5, fill_name);
                sqlite3_bind_int(st, 6, fill_artist);
                sqlite3_bind_int(st, 7, fill_length);
                /* ?10/?11: album and year shared ?5/?6 with the title and artist flags, so a filled album dropped the title */
                if (fill_album) sqlite3_bind_text(st, 10, op->album, -1, SQLITE_STATIC);
                if (fill_year) sqlite3_bind_int(st, 11, op->year);
                sqlite3_bind_int(st, 8, fill_album);
                sqlite3_bind_int(st, 9, fill_year);
                rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
                found = rc == SQLITE_OK && sqlite3_changes(lib->db) > 0;
                sqlite3_finalize(st);
            }
            if (rc == SQLITE_OK && fill_artist) rc = sel_library_tag_composer(lib->db, op->key, op->value);
            sqlite3_exec(lib->db, rc == SQLITE_OK ? "COMMIT" : "ROLLBACK", NULL, NULL, NULL);
        }
    } else if (op->op == SEL_USER_LOUDNESS_GET) {
        sqlite3_stmt* st = NULL;
        rc = sqlite3_prepare_v2(lib->db, "SELECT loudness_gain, loudness_prov FROM songs WHERE key = ?1", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) {
                rows = sqlite3_column_int64(st, 0);
                found = sqlite3_column_int(st, 1) != 0 ? 2 : 1;
            }
            sqlite3_finalize(st);
        }
    }
    if (rc == SQLITE_OK && (op->op == SEL_USER_RATING_SET || op->op == SEL_USER_RATING_DONE)) sel_user_rating_pending_refresh(lib);
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_USER;
    reply->argc = have_counts ? 6 : 3;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = rc == SQLITE_OK ? 1 + found : 0;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
    reply->args[2].type = SEL_ARG_INT; /* FLAG: rows in `flags`; FLAG_EXPORT: lines written */
    reply->args[2].v.i = (int32_t)rows;
    if (have_counts) { /* COUNTS: [2..5] = history, flags, notes, pending_push */
        for (i = 0; i < 4; i++) {
            reply->args[2 + i].type = SEL_ARG_INT;
            reply->args[2 + i].v.i = counts[i];
        }
    }
}
