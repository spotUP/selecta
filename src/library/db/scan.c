/* SEL_LIB_REQ_SCAN_BATCH (plan Phase 4, I158): writes one batch of catalogue rows into `files` and
 * `songs` inside one transaction. Runs on the worker, which owns the connection. Re-scanning a path
 * updates its rows in place (the song key is unique), so a scan is idempotent. */
#include "db_internal.h"
#include "../../core/count.h"
#include "schema.h"
#include "selecta/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char SQL_FILE[] =
    "INSERT OR REPLACE INTO files(source, path, format, artist, name, md5, size) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7)";
#define SAME_FILE "COALESCE(excluded.md5 = md5, excluded.size = size, 0)"
#define NEW_GENRE "excluded.genre IS NOT NULL AND excluded.genre_prov >= genre_prov"
static const char SQL_SONG[] =
    "INSERT INTO songs(key, source, path, name, artist, format, year, duration_ms, md5, size, added, album, publisher, genre, genre_prov)"
    " VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15)"
    " ON CONFLICT(key) DO UPDATE SET name="
    /* I1314a2: the same file scanned again without a title, author or length keeps what a play filled (user.c
     * SEL_USER_META_FILL): the scan had nothing better. Same file = same md5 when both are known (the md5 pass runs later, so
     * a scan row often has none), else the same size. A changed file takes the scan's values. */
    SEL_SONG_TAG_KEEP_AT(name, "excluded.key",
                         "CASE WHEN " SAME_FILE " AND " SEL_SONG_NAME_PLACEHOLDER("excluded.name", "excluded.path")
                         " AND NOT " SEL_SONG_NAME_PLACEHOLDER("name", "path") " THEN name ELSE excluded.name END")
    ", artist=" SEL_SONG_TAG_KEEP_AT(artist, "excluded.key",
                                     "CASE WHEN " SAME_FILE " AND COALESCE(excluded.artist, '') = '' THEN artist ELSE excluded.artist END")
    ", album=" SEL_SONG_TAG_KEEP_AT(album, "excluded.key", "COALESCE(excluded.album, album)")
    ", format=excluded.format, year=" SEL_SONG_TAG_KEEP_AT(year, "excluded.key", "excluded.year") ","
    " duration_ms=CASE WHEN " SAME_FILE " AND excluded.duration_ms IS NULL THEN duration_ms ELSE excluded.duration_ms END,"
    " md5=excluded.md5, size=excluded.size,"
    /* I1521a: a source without group keeps what an earlier sync or the uadedb bake wrote */
    " publisher=COALESCE(excluded.publisher, publisher),"
    /* I1392a-8C4F: precedence user edit (tag.genre) > source or file tag (3) > DEViLBOX lookup (2) > format family (1). A scan
     * row's genre replaces the stored one only at the same or a higher rank; the right-hand sides read the old genre_prov. */
    " genre=" SEL_SONG_TAG_KEEP_AT(genre, "excluded.key", "CASE WHEN " NEW_GENRE " THEN excluded.genre ELSE genre END")
    ", genre_prov=CASE WHEN " NEW_GENRE " THEN excluded.genre_prov ELSE genre_prov END";
#undef SAME_FILE
#undef NEW_GENRE

/* I1392o-8C4F: the fallback genre of a song no source, tag or lookup names: its format family. Tracker and Amiga formats are
 * "Amiga", SID is "C64", other chip formats are "Chip", plain music files (MP3, FLAC, WAV) have none (NULL). The name's own
 * file part decides, so an Amiga prefix ("mod.x") is seen. Stored at genre_prov 1: any real genre replaces it. */
const char* sel_genre_of_family(const char* path) {
    const char* base = path != NULL ? strrchr(path, '/') : NULL;
    uint32_t fam;

    if (path == NULL) return NULL;
    fam = sel_platform_of_name(base != NULL ? base + 1 : path);
    switch (fam) {
    case SEL_PLATFORM_FAMILY_MUSIC: return NULL;
    case SEL_PLATFORM_FAMILY_AMIGA:
    case SEL_PLATFORM_FAMILY_PC_TRACKER: return "Amiga";
    case SEL_PLATFORM_FAMILY_COMMODORE_64: return "C64";
    default: return "Chip";
    }
}

static void bind_text(sqlite3_stmt* st, int i, const char* s) {
    if (s != NULL && s[0] != '\0') {
        sqlite3_bind_text(st, i, s, -1, SQLITE_STATIC);
    } else {
        sqlite3_bind_null(st, i);
    }
}

static void bind_positive(sqlite3_stmt* st, int i, sqlite3_int64 v) {
    if (v > 0) {
        sqlite3_bind_int64(st, i, v);
    } else {
        sqlite3_bind_null(st, i);
    }
}

/* I285n2d (design 2026-11-25-i285n2-merge-saved-row section 3, re-pin guard): 1 when a saved local file is linked to the online key
 * by sticker origin (index stickers_origin leads by value). A pin of that key would add the online songs row back. */
static int origin_owned(sqlite3* db, const char* online) {
    sqlite3_stmt* st = NULL;
    int owned = 0;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM stickers WHERE name='origin' AND value=?1 AND key<>?1 LIMIT 1", -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, online, -1, SQLITE_STATIC);
    owned = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return owned;
}

/* I1443 (Johan 2026-11-27 "Copy credits over"): an HVSC song also lives as the Modland mirror row
 * modland:pub/modules/HVSC/<path>. The credits an HVSC sync fills (artist, album = releasing group, year; sync_services.c fill_row)
 * are copied onto that mirror row, and a Modland row written later takes them from its hvsc twin, so the order of the two syncs
 * does not matter. Only empty fields are filled; a value the mirror row already has stays. Returns the SQLite code; *st is
 * prepared on first use (2 MB tier heap, I577). */
#define SEL_MODLAND_HVSC "pub/modules/HVSC/"
static int copy_hvsc_credits(sqlite3* db, sqlite3_stmt** st, const sel_scan_row* r) {
    char dst[1200];
    char src[1200];
    int rc;

    if (strcmp(r->source, "hvsc") == 0) {
        snprintf(dst, sizeof dst, "modland:" SEL_MODLAND_HVSC "%s", r->path);
        snprintf(src, sizeof src, "hvsc:%s", r->path);
    } else if (strcmp(r->source, "modland") == 0 && strncmp(r->path, SEL_MODLAND_HVSC, sizeof SEL_MODLAND_HVSC - 1u) == 0) {
        snprintf(dst, sizeof dst, "modland:%s", r->path);
        snprintf(src, sizeof src, "hvsc:%s", r->path + sizeof SEL_MODLAND_HVSC - 1u);
    } else {
        return SQLITE_OK;
    }
    if (*st == NULL) {
        rc = sqlite3_prepare_v2(db,
                                "UPDATE songs SET"
                                " artist=COALESCE(NULLIF(artist, ''), (SELECT NULLIF(artist, '') FROM songs WHERE key=?2)),"
                                " album=COALESCE(NULLIF(album, ''), (SELECT NULLIF(album, '') FROM songs WHERE key=?2)),"
                                " year=COALESCE(NULLIF(year, 0), (SELECT NULLIF(year, 0) FROM songs WHERE key=?2))"
                                " WHERE key=?1 AND (COALESCE(artist, '') = '' OR COALESCE(album, '') = '' OR COALESCE(year, 0) = 0)"
                                " AND EXISTS (SELECT 1 FROM songs WHERE key=?2)",
                                -1, st, NULL);
        if (rc != SQLITE_OK) return rc;
    }
    sqlite3_reset(*st);
    sqlite3_bind_text(*st, 1, dst, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(*st, 2, src, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(*st);
    if (rc != SQLITE_DONE) return rc;
    if (strcmp(r->source, "hvsc") == 0 && sqlite3_changes(db) > 0) {
        /* the mirror row's composer row follows its (maybe just filled) artist; a modland row is tagged by the caller */
        sqlite3_stmt* sa = NULL;
        char artist[512];

        artist[0] = '\0';
        rc = sqlite3_prepare_v2(db, "SELECT artist FROM songs WHERE key=?1", -1, &sa, NULL);
        if (rc != SQLITE_OK) return rc;
        sqlite3_bind_text(sa, 1, dst, -1, SQLITE_STATIC);
        if (sqlite3_step(sa) == SQLITE_ROW && sqlite3_column_type(sa, 0) == SQLITE_TEXT) {
            snprintf(artist, sizeof artist, "%s", (const char*)sqlite3_column_text(sa, 0));
        }
        sqlite3_finalize(sa);
        return sel_library_tag_composer(db, dst, artist);
    }
    return SQLITE_OK;
}

/* 8c4f row 4b: the longest a queued chip/sidebar/search read waits behind a sync write batch (one slice). ~20 ms is one frame
 * budget on the desktop and one DOS tick on the Amiga; a shorter slice adds a COMMIT (journal sync) per slice for no visible gain. */
enum { SCAN_SLICE_MS = 20 };

void sel_library_scan_batch(sel_library* lib, const sel_scan_batch* b, sel_message* reply) {
    sqlite3_stmt* sf = NULL;
    sqlite3_stmt* ss = NULL;
    sqlite3_stmt* so = NULL; /* the song's album and artist before the upsert (I687b) */
    sqlite3_stmt* sd = NULL; /* drops the artwork of the album a retag emptied */
    sqlite3_stmt* sd2 = NULL; /* then the albums row itself (second statement of SEL_SQL_ALBUM_DROP) */
    sqlite3_stmt* sc = NULL; /* drops the row's chip.* stickers (I1521a-CHIPSTALE) */
    sqlite3_stmt* sh = NULL; /* I1443: HVSC credits onto the Modland mirror row (copy_hvsc_credits) */
    const char* drop_tail = NULL;
    sel_dup_stmts dup = {0}; /* I1094b: prepared once for the whole batch */
    int rc;
    int written = 0;
    int64_t fresh = 0; /* I790: songs of this batch that were not in the catalogue yet */
    uint32_t i;
    char key[1200];
    uint32_t t0 = lib->host->clock_ms != NULL ? lib->host->clock_ms(lib->host) : 0u;
    uint32_t used = b->count; /* 8c4f row 4b: rows this slice consumed (written + pin-skipped); the caller resends from here */

    rc = sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, SQL_FILE, -1, &sf, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, SQL_SONG, -1, &ss, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, "SELECT album, artist FROM songs WHERE key=?1", -1, &so, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, "DELETE FROM stickers WHERE key=?1 AND name>='chip.' AND name<'chip/'", -1, &sc, NULL);
    }

    for (i = 0; rc == SQLITE_OK && i < b->count; i++) {
        const sel_scan_row* r = &b->rows[i];
        char old_album[512];
        char old_artist[512];
        char old_md5[33];
        int had_album = 0;
        int old_rc;

        snprintf(key, sizeof key, "%s:%s", r->source, r->path);
        if (b->pin && origin_owned(lib->db, key)) continue; /* the saved file's row stands in: no new online row */
        sel_dup_md5_of_c(lib->db, &dup, key, old_md5);
        sqlite3_reset(sf);
        sqlite3_bind_text(sf, 1, r->source, -1, SQLITE_STATIC);
        sqlite3_bind_text(sf, 2, r->path, -1, SQLITE_STATIC);
        bind_text(sf, 3, r->format);
        bind_text(sf, 4, r->artist);
        bind_text(sf, 5, r->name);
        bind_text(sf, 6, r->md5);
        bind_positive(sf, 7, r->size);
        rc = sqlite3_step(sf);
        if (rc != SQLITE_DONE) {
            break;
        }
        sqlite3_reset(so);
        sqlite3_bind_text(so, 1, key, -1, SQLITE_STATIC);
        old_rc = sqlite3_step(so);
        if (old_rc == SQLITE_DONE) {
            fresh++;
        }
        if (old_rc == SQLITE_ROW && sqlite3_column_type(so, 0) == SQLITE_TEXT) {
            snprintf(old_album, sizeof old_album, "%s", (const char*)sqlite3_column_text(so, 0));
            snprintf(old_artist, sizeof old_artist, "%s",
                     sqlite3_column_type(so, 1) == SQLITE_TEXT ? (const char*)sqlite3_column_text(so, 1) : "");
            had_album = 1;
        }
        sqlite3_reset(so);
        sqlite3_reset(ss);
        sqlite3_bind_text(ss, 1, key, -1, SQLITE_STATIC);
        sqlite3_bind_text(ss, 2, r->source, -1, SQLITE_STATIC);
        sqlite3_bind_text(ss, 3, r->path, -1, SQLITE_STATIC);
        bind_text(ss, 4, r->name);
        bind_text(ss, 5, r->artist);
        bind_text(ss, 6, r->format);
        bind_positive(ss, 7, r->year);
        bind_positive(ss, 8, r->duration_ms);
        bind_text(ss, 9, r->md5);
        bind_positive(ss, 10, r->size);
        sqlite3_bind_int64(ss, 11, b->now);
        bind_text(ss, 12, r->album);
        bind_text(ss, 13, r->publisher);
        {
            int prov = 3;
            const char* genre = r->genre;

            if (genre == NULL || genre[0] == '\0') {
                genre = sel_genre_of_family(r->path);
                prov = 1;
            }
            bind_text(ss, 14, genre);
            sqlite3_bind_int(ss, 15, genre != NULL ? prov : 0);
        }
        rc = sqlite3_step(ss);
        if (rc != SQLITE_DONE) {
            break;
        }
        /* I1521a-CHIPSTALE: chip.* stickers are this scan's own measurement; the scan's annotate (local.c annotate_chips) writes the
         * new set after the batch, so a file that changed or lost chips keeps none of the old ones. */
        sqlite3_reset(sc);
        sqlite3_bind_text(sc, 1, key, -1, SQLITE_STATIC);
        rc = sqlite3_step(sc);
        if (rc != SQLITE_DONE) {
            break;
        }
        rc = copy_hvsc_credits(lib->db, &sh, r);
        if (rc != SQLITE_OK) {
            break;
        }
        if (had_album && (strcmp(old_album, r->album ? r->album : "") != 0 ||
                          strcmp(old_artist, r->artist ? r->artist : "") != 0)) {
            /* The song moved off its album (a retag): drop the albums row it emptied, with its artwork. The drop statements are
             * large (repeated subqueries), so they are prepared on first use only: a first scan never needs them and must still
             * fit the 512 KB heap of the 2 MB tier (I577). */
            if (sd == NULL) {
                rc = sqlite3_prepare_v2(lib->db, SEL_SQL_ALBUM_DROP, -1, &sd, &drop_tail);
                if (rc == SQLITE_OK) {
                    rc = sqlite3_prepare_v2(lib->db, drop_tail, -1, &sd2, NULL);
                }
                if (rc != SQLITE_OK) {
                    break;
                }
            }
            sqlite3_reset(sd);
            sqlite3_bind_text(sd, 1, old_album, -1, SQLITE_STATIC);
            sqlite3_bind_text(sd, 2, old_artist, -1, SQLITE_STATIC);
            rc = sqlite3_step(sd);
            if (rc != SQLITE_DONE) {
                break;
            }
            sqlite3_reset(sd2);
            sqlite3_bind_text(sd2, 1, old_album, -1, SQLITE_STATIC);
            sqlite3_bind_text(sd2, 2, old_artist, -1, SQLITE_STATIC);
            rc = sqlite3_step(sd2);
            if (rc != SQLITE_DONE) {
                break;
            }
        }
        if (r->artist != NULL && r->artist[0] != '\0') {
            rc = sel_library_tag_composer(lib->db, key, r->artist);
        } else {
            /* I1314a2: a row scanned without an author may have kept the artist a play filled (SQL_SONG); its composer row follows
             * the stored artist, not the empty scan */
            char kept[512];
            kept[0] = '\0';
            sqlite3_reset(so);
            sqlite3_bind_text(so, 1, key, -1, SQLITE_STATIC);
            if (sqlite3_step(so) == SQLITE_ROW && sqlite3_column_type(so, 1) == SQLITE_TEXT) {
                snprintf(kept, sizeof kept, "%s", (const char*)sqlite3_column_text(so, 1));
            }
            sqlite3_reset(so);
            rc = sel_library_tag_composer(lib->db, key, kept);
        }
        if (rc != SQLITE_OK) {
            break;
        }
        /* I1094b: a batch of 32..256 rows regroups the md5 groups it touched (index seeks); one sel_dup_rebuild per batch would scan the
         * whole catalogue every 32 rows. */
        rc = sel_dup_after_c(lib->db, &dup, old_md5, key);
        if (rc != SQLITE_OK) {
            break;
        }
        written++;
        /* 8c4f row 4b: an interactive request waits for call_lock and this slice has run SCAN_SLICE_MS: commit the rows so far
         * (whole rows only) and reply; sel_library_request sends the rest after the read ran. No waiter: one transaction, as before. */
        if (SEL_COUNT_GET(&lib->fg_waiting) != 0u && lib->host->clock_ms != NULL
            && lib->host->clock_ms(lib->host) - t0 >= SCAN_SLICE_MS) {
            used = i + 1u;
            break;
        }
    }
    sqlite3_finalize(sf);
    sqlite3_finalize(ss);
    sqlite3_finalize(so);
    sqlite3_finalize(sc);
    sqlite3_finalize(sh);
    sel_dup_stmts_close(&dup);
    sqlite3_finalize(sd);
    sqlite3_finalize(sd2);
    if (rc == SQLITE_OK && b->new_day > 0 && fresh > 0 && b->count > 0) {
        /* I790: the New level of the source page reads one row per source and day */
        sqlite3_stmt* sn = NULL;

        rc = sqlite3_prepare_v2(lib->db,
                                "INSERT INTO source_new(source, day, n) VALUES(?1, ?2, ?3)"
                                " ON CONFLICT(source, day) DO UPDATE SET n=n+excluded.n",
                                -1, &sn, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(sn, 1, b->rows[0].source, -1, SQLITE_STATIC);
            sqlite3_bind_int64(sn, 2, b->new_day);
            sqlite3_bind_int64(sn, 3, fresh);
            rc = sqlite3_step(sn) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
        }
        sqlite3_finalize(sn);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(lib->db, "COMMIT", NULL, NULL, NULL);
    } else {
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        written = 0;
    }
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_SCAN_BATCH;
    reply->argc = 3;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = written;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
    reply->args[2].type = SEL_ARG_INT;
    reply->args[2].v.i = (int)used;
}

/* SEL_LIB_REQ_REMOVE (I161): deletes the files and songs rows of the listed paths (a changelog's
 * deleted: and moved: entries). A path that is not in the catalogue is not an error. */
void sel_library_remove(sel_library* lib, const sel_remove_batch* b, sel_message* reply) {
    sqlite3_stmt* sf = NULL;
    sqlite3_stmt* ss = NULL;
    int rc;
    int removed = 0;
    uint32_t i;
    char key[1200];
    char old_md5[33];

    rc = sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, "DELETE FROM files WHERE source=?1 AND path=?2", -1, &sf, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, "DELETE FROM songs WHERE key=?1", -1, &ss, NULL);
    }
    for (i = 0; rc == SQLITE_OK && i < b->count; i++) {
        snprintf(key, sizeof key, "%s:%s", b->source, b->paths[i]);
        sel_dup_md5_of(lib->db, key, old_md5);
        sqlite3_reset(sf);
        sqlite3_bind_text(sf, 1, b->source, -1, SQLITE_STATIC);
        sqlite3_bind_text(sf, 2, b->paths[i], -1, SQLITE_STATIC);
        rc = sqlite3_step(sf);
        if (rc != SQLITE_DONE) {
            break;
        }
        sqlite3_reset(ss);
        sqlite3_bind_text(ss, 1, key, -1, SQLITE_STATIC);
        rc = sqlite3_step(ss);
        if (rc != SQLITE_DONE) {
            break;
        }
        removed += sqlite3_changes(lib->db);
        rc = sel_dup_after(lib->db, old_md5, key); /* I1094b: the song is gone, its old group moves */
    }
    sqlite3_finalize(sf);
    sqlite3_finalize(ss);
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(lib->db, "COMMIT", NULL, NULL, NULL);
    } else {
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        removed = 0;
    }
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_REMOVE;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = removed;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}

/* SEL_LIB_REQ_PRUNE (RADIO-DBLCLICK-8C4F): `keep` is a source's complete new listing; every files/songs row of that source
 * missing from it is deleted through sel_library_remove. Likes, ratings and playlist entries are keyed by text and stay, so
 * a station that comes back under the same path links up again. An empty listing prunes nothing (an upstream outage). */
void sel_library_prune(sel_library* lib, const sel_remove_batch* keep, sel_message* reply) {
    sqlite3_stmt* st = NULL;
    sel_remove_batch gone;
    char** paths = NULL;
    uint32_t n = 0, cap = 0, i;
    int rc = SQLITE_OK;

    memset(reply, 0, sizeof *reply);
    if (keep->count != 0u) {
        rc = sqlite3_exec(lib->db, "CREATE TEMP TABLE IF NOT EXISTS prune_keep(path TEXT PRIMARY KEY);DELETE FROM prune_keep", NULL, NULL, NULL);
        if (rc == SQLITE_OK) {
            rc = sqlite3_prepare_v2(lib->db, "INSERT OR IGNORE INTO prune_keep(path) VALUES(?1)", -1, &st, NULL);
        }
        for (i = 0; rc == SQLITE_OK && i < keep->count; i++) {
            sqlite3_reset(st);
            sqlite3_bind_text(st, 1, keep->paths[i], -1, SQLITE_STATIC);
            rc = sqlite3_step(st) == SQLITE_DONE ? SQLITE_OK : SQLITE_ERROR;
        }
        sqlite3_finalize(st);
        st = NULL;
        if (rc == SQLITE_OK) {
            rc = sqlite3_prepare_v2(lib->db, "SELECT path FROM files WHERE source=?1 AND path NOT IN (SELECT path FROM prune_keep)", -1, &st, NULL);
        }
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, keep->source, -1, SQLITE_STATIC);
            while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
                const char* s = (const char*)sqlite3_column_text(st, 0);
                size_t len = s != NULL ? strlen(s) + 1u : 1u;
                char* p = (char*)malloc(len);

                if (n == cap) {
                    char** grown = (char**)realloc(paths, (cap ? cap * 2u : 64u) * sizeof *paths);
                    if (grown != NULL) {
                        paths = grown;
                        cap = cap ? cap * 2u : 64u;
                    }
                }
                if (p == NULL || n == cap) {
                    free(p);
                    rc = SQLITE_NOMEM;
                    break;
                }
                memcpy(p, s != NULL ? s : "", len);
                paths[n++] = p;
            }
            rc = rc == SQLITE_DONE ? SQLITE_OK : rc;
        }
        sqlite3_finalize(st);
        sqlite3_exec(lib->db, "DELETE FROM prune_keep", NULL, NULL, NULL);
    }
    if (rc == SQLITE_OK && n != 0u) {
        gone.source = keep->source;
        gone.paths = (const char* const*)paths;
        gone.count = n;
        sel_library_remove(lib, &gone, reply);
    } else {
        reply->kind = SEL_MSG_EVT;
        reply->argc = 2;
        reply->args[0].type = SEL_ARG_INT;
        reply->args[1].type = SEL_ARG_INT;
        reply->args[1].v.i = rc;
    }
    reply->id = SEL_LIB_REQ_PRUNE;
    for (i = 0; i < n; i++) {
        free(paths[i]);
    }
    free(paths);
}

/* Tables whose `key` column names a song; a move re-keys them all with the songs row. */
static const char* const KEYED_TABLES[] = {"history", "liked",  "kept",       "ratings",         "cues",
                                           "notes",   "flags",  "stickers",   "genre_cache",     "pending_push",
                                           "playlist_entries"};

static int exec_bind2(sqlite3* db, const char* sql, const char* a, const char* b, const char* c, const char* d,
                      const char* e, int* changes) {
    sqlite3_stmt* st = NULL;
    const char* v[5];
    int rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    int i;

    v[0] = a;
    v[1] = b;
    v[2] = c;
    v[3] = d;
    v[4] = e;
    /* a statement may name fewer parameters than the caller passes; binding past its count is SQLITE_RANGE (I285n2j) */
    for (i = 0; rc == SQLITE_OK && i < 5 && i < sqlite3_bind_parameter_count(st) && v[i] != NULL; i++) {
        rc = sqlite3_bind_text(st, i + 1, v[i], -1, SQLITE_STATIC);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_step(st);
        rc = rc == SQLITE_DONE ? SQLITE_OK : rc;
    }
    sqlite3_finalize(st);
    if (changes != NULL) {
        *changes = rc == SQLITE_OK ? sqlite3_changes(db) : 0;
    }
    return rc;
}

/* SEL_LIB_REQ_MOVE (I161b): re-keys one song in place so everything stored under its key survives. */
void sel_library_move(sel_library* lib, const sel_move* m, sel_message* reply) {
    char oldkey[1200];
    char newkey[1200];
    char sql[160];
    char old_md5[33];
    char shadow_md5[33];
    int moved = 0;
    int changes = 0;
    int rc;
    size_t t;

    snprintf(oldkey, sizeof oldkey, "%s:%s", m->source, m->from);
    snprintf(newkey, sizeof newkey, "%s:%s", m->to->source, m->to->path);
    sel_dup_md5_of(lib->db, oldkey, old_md5);
    sel_dup_md5_of(lib->db, newkey, shadow_md5); /* a song already at the new key is replaced */
    rc = sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL);
    if (rc == SQLITE_OK && strcmp(oldkey, newkey) != 0) {
        rc = exec_bind2(lib->db, "DELETE FROM songs WHERE key=?1 AND EXISTS(SELECT 1 FROM songs WHERE key=?2)", newkey,
                        oldkey, NULL, NULL, NULL, NULL);
        if (rc == SQLITE_OK) {
            rc = exec_bind2(lib->db, "DELETE FROM files WHERE source=?1 AND path=?2 AND EXISTS("
                                     "SELECT 1 FROM files WHERE source=?1 AND path=?3)",
                            m->to->source, m->to->path, m->from, NULL, NULL, NULL);
        }
    }
    if (rc == SQLITE_OK) {
        sqlite3_stmt* st = NULL;

        rc = sqlite3_prepare_v2(lib->db,
                                "UPDATE songs SET key=?1, path=?2, name=" SEL_SONG_TAG_KEEP_AT(name, "?6", "?3")
                                ", artist=" SEL_SONG_TAG_KEEP_AT(artist, "?6", "?4") ", format=?5 WHERE key=?6", -1, &st,
                                NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, newkey, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, m->to->path, -1, SQLITE_STATIC);
            bind_text(st, 3, m->to->name);
            bind_text(st, 4, m->to->artist);
            bind_text(st, 5, m->to->format);
            sqlite3_bind_text(st, 6, oldkey, -1, SQLITE_STATIC);
            rc = sqlite3_step(st);
            rc = rc == SQLITE_DONE ? SQLITE_OK : rc;
            moved = rc == SQLITE_OK ? sqlite3_changes(lib->db) : 0;
        }
        sqlite3_finalize(st);
    }
    if (rc == SQLITE_OK && moved > 0) {
        sqlite3_stmt* st = NULL;

        rc = sqlite3_prepare_v2(lib->db,
                                "UPDATE files SET path=?1, format=?2, artist=?3, name=?4 WHERE source=?5 AND path=?6", -1,
                                &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, m->to->path, -1, SQLITE_STATIC);
            bind_text(st, 2, m->to->format);
            bind_text(st, 3, m->to->artist);
            bind_text(st, 4, m->to->name);
            sqlite3_bind_text(st, 5, m->source, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 6, m->from, -1, SQLITE_STATIC);
            rc = sqlite3_step(st);
            rc = rc == SQLITE_DONE ? SQLITE_OK : rc;
        }
        sqlite3_finalize(st);
        for (t = 0; rc == SQLITE_OK && t < sizeof KEYED_TABLES / sizeof KEYED_TABLES[0]; t++) {
            snprintf(sql, sizeof sql, "UPDATE OR REPLACE %s SET key=?1 WHERE key=?2", KEYED_TABLES[t]);
            rc = exec_bind2(lib->db, sql, newkey, oldkey, NULL, NULL, NULL, &changes);
        }
        /* I1094b: the key of a group member changed (dup_of names keys), and a song at the new key was replaced */
        if (rc == SQLITE_OK) rc = sel_dup_after(lib->db, old_md5, newkey);
        if (rc == SQLITE_OK && shadow_md5[0] != '\0' && strcmp(shadow_md5, old_md5) != 0) rc = sel_dup_regroup(lib->db, shadow_md5);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(lib->db, "COMMIT", NULL, NULL, NULL);
    } else {
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        moved = 0;
    }
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_MOVE;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = moved > 0;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}

/* I285n2b (design 2026-11-25-i285n2-merge-saved-row section 3, D3): moves what the online row `origin` holds onto the saved file row
 * `file`; the file value wins and the online value only fills gaps. Caller owns the transaction. */
static int merge_one_origin(sqlite3* db, const char* file, const char* origin) {
    /* ?1 is the file key, ?2 the origin key. */
    static const char* const pre[] = {
        "DELETE FROM stickers WHERE key=?2 AND name IN ('lengths_ms', 'origin')", /* the file scan measures its own length */
        "DELETE FROM cues WHERE key=?2 AND EXISTS(SELECT 1 FROM cues WHERE key=?1)"}; /* idx collide: the file's cues win as a set */
    static const char* const drop[] = {"DELETE FROM song_strings WHERE key=?2", "DELETE FROM song_meta_key WHERE key IN (?1, ?2)",
                                       "DELETE FROM songdb_cache WHERE key=?2", "DELETE FROM song_composers WHERE song_key=?2",
                                       "DELETE FROM files WHERE (source, path) IN (SELECT source, path FROM songs WHERE key=?2)",
                                       "DELETE FROM songs WHERE key=?2"};
    char sql[200];
    char md5_origin[33];
    char md5_file[33];
    size_t t;
    int rc = SQLITE_OK;

    sel_dup_md5_of(db, origin, md5_origin);
    sel_dup_md5_of(db, file, md5_file);
    for (t = 0; rc == SQLITE_OK && t < sizeof pre / sizeof pre[0]; t++) rc = exec_bind2(db, pre[t], file, origin, NULL, NULL, NULL, NULL);
    for (t = 0; rc == SQLITE_OK && t < sizeof KEYED_TABLES / sizeof KEYED_TABLES[0]; t++) {
        snprintf(sql, sizeof sql, "UPDATE OR IGNORE %s SET key=?1 WHERE key=?2", KEYED_TABLES[t]);
        rc = exec_bind2(db, sql, file, origin, NULL, NULL, NULL, NULL);
        if (rc == SQLITE_OK) {
            snprintf(sql, sizeof sql, "DELETE FROM %s WHERE key=?2", KEYED_TABLES[t]); /* what the file already had wins */
            rc = exec_bind2(db, sql, file, origin, NULL, NULL, NULL, NULL);
        }
    }
    if (rc == SQLITE_OK) rc = exec_bind2(db, "UPDATE OR IGNORE item_formats SET key=?1 WHERE key=?2", file, origin, NULL, NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = exec_bind2(db, "DELETE FROM item_formats WHERE key=?2", file, origin, NULL, NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = exec_bind2(db, "UPDATE OR IGNORE opened SET id=?1 WHERE id=?2", file, origin, NULL, NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = exec_bind2(db, "DELETE FROM opened WHERE id=?2", file, origin, NULL, NULL, NULL, NULL);
    for (t = 0; rc == SQLITE_OK && t < sizeof drop / sizeof drop[0]; t++) rc = exec_bind2(db, drop[t], file, origin, NULL, NULL, NULL, NULL);
    /* the cache and group rows of both keys changed; the online row left its md5 group */
    if (rc == SQLITE_OK) rc = sel_dup_after(db, md5_origin, file);
    if (rc == SQLITE_OK && strcmp(md5_file, md5_origin) != 0) rc = sel_dup_after(db, md5_file, file);
    return rc;
}

/* I285n2j (design 2026-11-25-i285n2-merge-saved-row section 7, D4a): the saved file `file` (plain path `path`) is gone, so its row turns
 * back into the online row `origin` with every user row intact. The merge pass ran first, so no songs row holds `origin`. Caller owns the
 * transaction. */
static int rekey_one_origin(sqlite3* db, const char* file, const char* origin, const char* path) {
    /* ?1 is the file key, ?2 the origin key, ?3 the file path. */
    static const char* const steps[] = {
        "DELETE FROM stickers WHERE key=?1 AND name IN ('origin', 'lengths_ms')", /* the online row measures its own length */
        "UPDATE songs SET key=?2, source='online', path=?2, md5=NULL, size=NULL WHERE key=?1",
        "DELETE FROM files WHERE source='local' AND path=?3",
        "UPDATE OR IGNORE item_formats SET key=?2 WHERE key=?1", "DELETE FROM item_formats WHERE key=?1",
        "UPDATE OR IGNORE opened SET id=?2 WHERE id=?1", "DELETE FROM opened WHERE id=?1",
        "DELETE FROM song_strings WHERE key=?1", "DELETE FROM song_meta_key WHERE key IN (?1, ?2)",
        "DELETE FROM songdb_cache WHERE key=?1", "DELETE FROM song_composers WHERE song_key=?1"};
    char sql[200];
    char md5_file[33];
    size_t t;
    int rc = SQLITE_OK;

    sel_dup_md5_of(db, file, md5_file);
    for (t = 0; rc == SQLITE_OK && t < sizeof steps / sizeof steps[0]; t++) rc = exec_bind2(db, steps[t], file, origin, path, NULL, NULL, NULL);
    for (t = 0; rc == SQLITE_OK && t < sizeof KEYED_TABLES / sizeof KEYED_TABLES[0]; t++) {
        snprintf(sql, sizeof sql, "UPDATE OR REPLACE %s SET key=?2 WHERE key=?1", KEYED_TABLES[t]);
        rc = exec_bind2(db, sql, file, origin, NULL, NULL, NULL, NULL);
    }
    if (rc == SQLITE_OK) rc = sel_dup_after(db, md5_file, origin); /* the file left its md5 group */
    return rc;
}

/* I285n2j: after the merge, every saved file row whose file is gone re-keys to its origin. Returns the SQLite code; *n counts re-keys. */
static int rekey_missing_origins(sqlite3* db, const sel_merge_origin_out* out, int* n) {
    static const char pick[] =
        "SELECT s.key, s.value, g.path FROM stickers s JOIN songs g ON g.key=s.key WHERE s.name='origin' AND s.key LIKE 'local:%'"
        " AND g.source='local' AND s.value<>s.key AND NOT EXISTS(SELECT 1 FROM songs WHERE key=s.value) LIMIT 1 OFFSET ?1";
    int skip = 0;
    int rc = SQLITE_OK;

    while (rc == SQLITE_OK) {
        sqlite3_stmt* st = NULL;
        char file[1200];
        char origin[1200];
        char path[1200];
        FILE* fp;
        int have = 0;

        rc = sqlite3_prepare_v2(db, pick, -1, &st, NULL);
        if (rc == SQLITE_OK) sqlite3_bind_int(st, 1, skip);
        if (rc == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
            snprintf(file, sizeof file, "%s", (const char*)sqlite3_column_text(st, 0));
            snprintf(origin, sizeof origin, "%s", (const char*)sqlite3_column_text(st, 1));
            snprintf(path, sizeof path, "%s", (const char*)sqlite3_column_text(st, 2));
            have = 1;
        }
        sqlite3_finalize(st);
        if (!have) break;
        if ((fp = fopen(path, "rb")) != NULL) { /* the file is still there: keep the row */
            fclose(fp);
            skip++;
            continue;
        }
        rc = sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
        if (rc == SQLITE_OK) rc = rekey_one_origin(db, file, origin, path);
        if (rc == SQLITE_OK) {
            rc = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL);
            (*n)++;
            if (rc == SQLITE_OK && out != NULL && out->text != NULL) { /* I285n2j3: the engine retargets queue entries of `file` */
                size_t used = strlen(out->text);
                size_t need = strlen(file) + strlen(origin) + 2u;
                if (need < out->cap - used) snprintf(out->text + used, out->cap - used, "%s\t%s\n", file, origin);
            }
        } else {
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        }
    }
    return rc;
}

/* I285n2b: every local row with an `origin` sticker whose online row still exists merges into the file row, one transaction each.
 * Idempotent: a merged online row is gone, so a second call finds nothing. Returns the SQLite code; *merged counts merges. */
static int merge_origins(sqlite3* db, int* merged) {
    static const char pick[] =
        "SELECT key, value FROM stickers WHERE name='origin' AND key LIKE 'local:%' AND value<>key"
        " AND EXISTS(SELECT 1 FROM songs WHERE key=stickers.value) AND EXISTS(SELECT 1 FROM songs WHERE key=stickers.key) LIMIT 1";
    int rc = SQLITE_OK;

    while (rc == SQLITE_OK) {
        sqlite3_stmt* st = NULL;
        char file[1200];
        char origin[1200];
        int have = 0;

        rc = sqlite3_prepare_v2(db, pick, -1, &st, NULL);
        if (rc == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
            snprintf(file, sizeof file, "%s", (const char*)sqlite3_column_text(st, 0));
            snprintf(origin, sizeof origin, "%s", (const char*)sqlite3_column_text(st, 1));
            have = 1;
        }
        sqlite3_finalize(st);
        if (!have) break;
        rc = sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
        if (rc == SQLITE_OK) rc = merge_one_origin(db, file, origin);
        if (rc == SQLITE_OK) {
            rc = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL);
            (*merged)++;
        } else {
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        }
    }
    return rc;
}

/* SEL_LIB_REQ_MERGE_ORIGIN (I285n2b): every saved file row merges with its online row (merge_origins); then a row whose file is gone
 * re-keys to its origin (I285n2j). Reply: INT [0] rows merged, [1] SQLite code. */
void sel_library_merge_origin(sel_library* lib, const sel_merge_origin_out* out, sel_message* reply) {
    int merged = 0;
    int rc = merge_origins(lib->db, &merged);

    if (rc == SQLITE_OK) rc = rekey_missing_origins(lib->db, out, &merged);
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_MERGE_ORIGIN;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = merged;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}

/* A YouTube video id: 11 characters of [A-Za-z0-9_-] (the characters cmd_SOURCE_SAVE keeps in the file name). */
static int youtube_id_ok(const char* s, size_t n) {
    size_t i;
    if (n != 11u) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return 0;
    }
    return 1;
}

/* I285n2l (design 2026-11-25-i285n2-merge-saved-row D6a): files saved before I285n2c wrote the `origin` sticker are named
 * `<11-char id>.<ext>` (cmd_SOURCE_SAVE). Each local row so named whose `youtube:<id>` row exists gets sticker origin (an existing
 * sticker wins), then merge_origins folds the online row into it (file wins, D3). The caller runs it once (meta `origin_backfill`).
 * The match is the exact id plus an existing youtube: row, not the save dir: the db never stored the dir a save used. A db with no
 * youtube: row (every Amiga db that never saw a Mac save) costs one PK range probe. Returns the SQLite code; *n counts merges. */
int sel_library_origin_backfill(sqlite3* db, int* n) {
    /* 11 id characters, a dot, an extension of at least one character with no dot or slash (checked again below) */
    static const char pick[] =
        "SELECT key, path FROM songs WHERE source='local' AND key LIKE 'local:%' AND path GLOB '*/[A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-]"
        "[A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-][A-Za-z0-9_-].?*'"
        " AND NOT EXISTS(SELECT 1 FROM stickers WHERE key=songs.key AND name='origin')";
    sqlite3_stmt* st = NULL;
    sqlite3_stmt* yt = NULL;
    sqlite3_stmt* put = NULL;
    int any = 0;
    int rc;

    *n = 0;
    rc = sqlite3_prepare_v2(db, "SELECT 1 FROM songs WHERE key>='youtube:' AND key<'youtube;' LIMIT 1", -1, &st, NULL);
    if (rc == SQLITE_OK) any = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    st = NULL;
    if (rc != SQLITE_OK || !any) return rc;
    rc = sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_prepare_v2(db, pick, -1, &st, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_prepare_v2(db, "SELECT 1 FROM songs WHERE key=?1", -1, &yt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_prepare_v2(db, "INSERT OR IGNORE INTO stickers(key, name, value) VALUES(?1, 'origin', ?2)", -1, &put, NULL);
    while (rc == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) {
        const char* key = (const char*)sqlite3_column_text(st, 0);
        const char* path = (const char*)sqlite3_column_text(st, 1);
        const char* base = path != NULL ? strrchr(path, '/') : NULL;
        const char* dot;
        char origin[24];

        if (key == NULL || base == NULL) continue;
        base++;
        dot = strchr(base, '.');
        if (dot == NULL || dot[1] == '\0' || strchr(dot + 1, '.') != NULL || !youtube_id_ok(base, (size_t)(dot - base))) continue;
        snprintf(origin, sizeof origin, "youtube:%.11s", base);
        sqlite3_reset(yt);
        sqlite3_bind_text(yt, 1, origin, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(yt) != SQLITE_ROW) continue; /* no online row: nothing to merge, no link guessed */
        sqlite3_reset(put);
        sqlite3_bind_text(put, 1, key, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(put, 2, origin, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(put) != SQLITE_DONE) rc = sqlite3_errcode(db);
    }
    sqlite3_finalize(st);
    sqlite3_finalize(yt);
    sqlite3_finalize(put);
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL);
    } else {
        sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        return rc;
    }
    return rc == SQLITE_OK ? merge_origins(db, n) : rc;
}

/* SEL_LIB_REQ_ANNOTATE (I162): sets duration and md5 of existing songs and stores their stickers
 * (subtune count, lengths, STIL notes). One transaction per batch. */
void sel_library_annotate(sel_library* lib, const sel_annotate_batch* b, sel_message* reply) {
    sqlite3_stmt* su = NULL;
    sqlite3_stmt* sf = NULL;
    sqlite3_stmt* sk = NULL;
    sqlite3_stmt* sg = NULL;
    int rc;
    int done = 0;
    uint32_t i, j;
    char key[1200];
    char old_md5[33];

    rc = sqlite3_exec(lib->db, "BEGIN", NULL, NULL, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db,
                                "UPDATE songs SET duration_ms=COALESCE(?2, duration_ms), md5=COALESCE(?3, md5) WHERE key=?1",
                                -1, &su, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db,
                                "UPDATE files SET md5=COALESCE(?3, md5) WHERE source=?1 AND path=?2", -1, &sf, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db, "INSERT OR REPLACE INTO stickers(key, name, value) VALUES(?1, ?2, ?3)", -1,
                                &sk, NULL);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(lib->db,
                                "UPDATE songs SET genre=?2, genre_prov=3 WHERE key=?1 AND genre_prov<=3"
                                " AND NOT EXISTS(SELECT 1 FROM stickers WHERE key=?1 AND name='tag.genre')",
                                -1, &sg, NULL);
    }
    for (i = 0; rc == SQLITE_OK && i < b->count; i++) {
        const sel_annotation* a = &b->items[i];
        int has_md5 = a->md5 != NULL && a->md5[0] != '\0';

        snprintf(key, sizeof key, "%s:%s", b->source, a->path);
        sel_dup_md5_of(lib->db, key, old_md5);
        sqlite3_reset(su);
        sqlite3_bind_text(su, 1, key, -1, SQLITE_STATIC);
        bind_positive(su, 2, a->duration_ms);
        bind_text(su, 3, has_md5 ? a->md5 : NULL);
        rc = sqlite3_step(su);
        if (rc != SQLITE_DONE) {
            break;
        }
        rc = SQLITE_OK;
        if (sqlite3_changes(lib->db) == 0) {
            continue;
        }
        sqlite3_reset(sf);
        sqlite3_bind_text(sf, 1, b->source, -1, SQLITE_STATIC);
        sqlite3_bind_text(sf, 2, a->path, -1, SQLITE_STATIC);
        bind_text(sf, 3, has_md5 ? a->md5 : NULL);
        if (sqlite3_step(sf) != SQLITE_DONE) {
            rc = SQLITE_ERROR;
            break;
        }
        rc = sel_dup_after(lib->db, old_md5, key); /* I1094b */
        if (rc != SQLITE_OK) {
            break;
        }
        for (j = 0; j < a->sticker_n; j++) {
            sqlite3_reset(sk);
            sqlite3_bind_text(sk, 1, key, -1, SQLITE_STATIC);
            sqlite3_bind_text(sk, 2, a->stickers[j].name, -1, SQLITE_STATIC);
            sqlite3_bind_text(sk, 3, a->stickers[j].value, -1, SQLITE_STATIC);
            if (sqlite3_step(sk) != SQLITE_DONE) {
                rc = SQLITE_ERROR;
                break;
            }
            /* I1392a-8C4F: a source's "genre" note (Hippo, UHC) is the song's genre at rank 3, under a user edit. */
            if (strcmp(a->stickers[j].name, "genre") == 0 && a->stickers[j].value != NULL && a->stickers[j].value[0] != '\0') {
                sqlite3_reset(sg);
                sqlite3_bind_text(sg, 1, key, -1, SQLITE_STATIC);
                sqlite3_bind_text(sg, 2, a->stickers[j].value, -1, SQLITE_STATIC);
                if (sqlite3_step(sg) != SQLITE_DONE) {
                    rc = SQLITE_ERROR;
                    break;
                }
            }
        }
        done++;
    }
    sqlite3_finalize(su);
    sqlite3_finalize(sf);
    sqlite3_finalize(sk);
    sqlite3_finalize(sg);
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(lib->db, "COMMIT", NULL, NULL, NULL);
    } else {
        sqlite3_exec(lib->db, "ROLLBACK", NULL, NULL, NULL);
        done = 0;
    }
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_ANNOTATE;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = done;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}

/* SEL_LIB_REQ_META (I161a): one row of the meta table, read or written (e.g. "modland.new_this_week"). */
void sel_library_meta(sel_library* lib, const sel_meta_op* op, sel_message* reply) {
    sqlite3_stmt* st = NULL;
    int found = 0;
    int rc;

    if (op->set) {
        rc = sqlite3_prepare_v2(lib->db, "INSERT OR REPLACE INTO meta(key, value) VALUES(?1, ?2)", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 2, op->value, -1, SQLITE_STATIC);
            rc = sqlite3_step(st);
            found = rc == SQLITE_DONE;
            rc = found ? SQLITE_OK : rc;
        }
    } else {
        if (op->cap > 0) {
            op->value[0] = '\0';
        }
        rc = sqlite3_prepare_v2(lib->db, "SELECT value FROM meta WHERE key=?1", -1, &st, NULL);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(st, 1, op->key, -1, SQLITE_STATIC);
            rc = sqlite3_step(st);
            if (rc == SQLITE_ROW) {
                const char* v = (const char*)sqlite3_column_text(st, 0);
                if (v != NULL && op->cap > 0) {
                    snprintf(op->value, op->cap, "%s", v);
                }
                found = 1;
                rc = SQLITE_OK;
            } else if (rc == SQLITE_DONE) {
                rc = SQLITE_OK;
            }
        }
    }
    sqlite3_finalize(st);
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_META;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = found;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}

/* SEL_LIB_REQ_SRCSTATE (I894a6): one per-source state blob, see sel_srcstate_op. */
void sel_library_srcstate(sel_library* lib, const sel_srcstate_op* op, sel_message* reply) {
    sqlite3_stmt* st = NULL;
    int found = 0;
    int rc;

    if (op->set && op->data == NULL) {
        rc = sqlite3_prepare_v2(lib->db, "DELETE FROM source_state WHERE source=?1 AND key=?2", -1, &st, NULL);
    } else if (op->set) {
        rc = sqlite3_prepare_v2(lib->db, "INSERT OR REPLACE INTO source_state(source, key, value) VALUES(?1, ?2, ?3)", -1,
                                &st, NULL);
    } else {
        rc = sqlite3_prepare_v2(lib->db, "SELECT value FROM source_state WHERE source=?1 AND key=?2", -1, &st, NULL);
    }
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(st, 1, op->source, -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 2, op->key, -1, SQLITE_STATIC);
        if (op->set && op->data != NULL) {
            sqlite3_bind_blob(st, 3, op->data, (int)op->len, SQLITE_STATIC);
        }
        rc = sqlite3_step(st);
        if (op->set) {
            found = rc == SQLITE_DONE;
            rc = found ? SQLITE_OK : rc;
        } else if (rc == SQLITE_ROW) {
            const void* v = sqlite3_column_blob(st, 0);
            uint32_t n = (uint32_t)sqlite3_column_bytes(st, 0);

            ((sel_srcstate_op*)op)->len = n;
            if (op->data != NULL && v != NULL) {
                memcpy(op->data, v, n < op->cap ? n : op->cap);
            }
            found = 1;
            rc = SQLITE_OK;
        } else if (rc == SQLITE_DONE) {
            rc = SQLITE_OK;
        }
    }
    sqlite3_finalize(st);
    memset(reply, 0, sizeof *reply);
    reply->kind = SEL_MSG_EVT;
    reply->id = SEL_LIB_REQ_SRCSTATE;
    reply->argc = 2;
    reply->args[0].type = SEL_ARG_INT;
    reply->args[0].v.i = found;
    reply->args[1].type = SEL_ARG_INT;
    reply->args[1].v.i = rc;
}
