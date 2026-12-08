/* The Your Library item list: pinned rows, playlists, albums, artists, composers and sources in one query (design doc
 * 2026-10-29-desktop-library-architecture.md section 2, I678a). The SQL is assembled from one part per kind in the caller's mask,
 * so a chip that wants only albums does not pay for the artist scan. Rows stream through op->row like SEL_COMPOSER_LIST: SQLite
 * sorts and windows (ORDER BY ... LIMIT/OFFSET, SNAPPY-ITEMS-PAGED-8C4F; each bulk part capped at the window end, CHIP-SNAPPY-8C4F)
 * and a narrow count (or, under a name filter, COUNT(*) OVER ()) carries the total, so a 30 000 album
 * library never lands in one array and the caller still learns the total (reply [2]). Albums, artists and formats read the v37
 * summary tables (album_items, artist_items, format_items), not a songs aggregate.
 *
 * Reused, not reinvented: the maintained tables composers (v7) and source_songs (v8) for their counts, the genre op streaming path
 * (sel_genre_call buffers the rows on the worker and replays them on the caller's thread), history.key and playlist_entries keys. */
#include "db_internal.h"
#include "schema.h"
#include <stdlib.h>
#include <unistd.h>

#include "../composer.h"
#include "../source.h"

#include <selecta/platform.h>
#include <selecta/library_item.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Columns of every part: 1 kind, 2 key, 3 name, 4 sub, 5 songs, 6 added, 7 last_played, 8 art_id, 9 pinned, 10 sort name, 11 tie, 12 opened (opened table, I678c). */
#define PART_LIKED \
    "SELECT 0,'liked','Top Rated','',(SELECT COUNT(*) FROM ratings WHERE rating>=4),0,0,0,1,'',0,0"
#define PART_RECENT \
    "SELECT 1,'recent','Recently Played','',(SELECT COUNT(DISTINCT key) FROM history),0," \
    "IFNULL((SELECT MAX(played_at) FROM history),0),0,1,'',0,0"
#define PART_LOCAL \
    "SELECT 2,'local','Local Files','',IFNULL((SELECT n FROM source_songs WHERE source='local'),0),0,0,0,1,'',0,0"
/* Playlists in creation order (ids grow); added = id, as the sidebar used. Owner "You", except a list a source sync made
 * (PLAYLIST-BYYOU-CHIP-8C4F: Johan's By You chip kept 77 HippoPlayer lists): its owner is the sync folder's name. */
#define PART_PLAYLIST \
    "SELECT 3,CAST(p.id AS TEXT),p.name,IFNULL((SELECT f.name FROM folders f WHERE f.id=p.folder_id AND f.parent_id IS NULL AND f.name IN " \
    SEL_SYNC_FOLDER_NAMES "),'You'),(SELECT COUNT(*) FROM playlist_entries e WHERE e.playlist_id=p.id),p.id," \
    "IFNULL((SELECT MAX(h.played_at) FROM playlist_entries e JOIN history h ON h.key=e.key WHERE e.playlist_id=p.id),0),0,0," \
    "'',p.id," \
    "IFNULL((SELECT at FROM opened WHERE kind=3 AND id=CAST(p.id AS TEXT)),0) FROM playlists p WHERE p.name NOT IN " SEL_RADIO_LIST_NAMES /* I1558: the radio lists are PART_RADIO rows */
#define PART_ALBUM_(src) \
    "SELECT 4,CAST(a.id AS TEXT),a.name,IFNULL(a.artist,''),IFNULL(ai.n,0),IFNULL(ai.added_max,0),IFNULL(la.t,0),a.id,0," \
    "a.name,a.id," \
    "IFNULL((SELECT at FROM opened WHERE kind=4 AND id=CAST(a.id AS TEXT)),0) FROM " src " a" \
    " LEFT JOIN album_items ai ON ai.name=a.name AND ai.artist_key=IFNULL(a.artist,'')" \
    " LEFT JOIN la ON la.al IS a.name AND la.ar IS a.artist"
/* CHIP-SNAPPY-8C4F page read: each bulk part takes only its first ?4 (offset + limit) rows by its sort name from a narrow base before
 * the per-row joins and subqueries run, so no part is evaluated in full; the union of every part's top ?4 holds the page's rows. */
#define NAME_HAS(col) "(?1 IS NULL OR instr(lower(" col "),lower(?1))>0)"
#define PAGE_BY(col, tie) " ORDER BY " col " COLLATE NOCASE" tie " LIMIT ?4)"
#define PART_ALBUM PART_ALBUM_("albums")
#define PAGE_ALBUM PART_ALBUM_("(SELECT id,name,artist FROM albums WHERE " NAME_HAS("name") PAGE_BY("name", ",id"))
#define COUNT_ALBUM "SELECT 4,'',name,'',0,0,0,0,0,'',0,0 FROM albums"
/* SNAPPY-ITEMS-PAGED-8C4F: albums walk the albums table (an album with no songs left still lists, 0 songs) and probe album_items (schema
 * v37, maintained by the songs triggers) by its primary key for the count and newest add: no GROUP BY over songs. */
#define PERSON_PK(x) "IFNULL(NULLIF(sel_person(" x "),'')," x ")"
#define PERSON_PROPER(x) "(" x " GLOB '*[A-Z]*' AND " x " NOT GLOB '*[_,]*')"
/* 8C4F: one row per person (sel_person key), so "Brimble, Allister" and "allister brimble" are one artist, named by the best spelling
 * (properly cased first, then most songs). SNAPPY-ITEMS-PAGED-8C4F: the rows are artist_items (schema v37: one row per person, the
 * triggers keep name, n and added_max), plus the album-only artists (an album artist with no song credit: few rows, 0 songs).
 * shortcut: an album-only person with several spellings is named by MIN(spelling), not the best one; pick like V37_PERSON if it shows. */
#define PART_ARTIST_(src) \
    "SELECT 5,r.name,r.name,'',r.n,r.ad,IFNULL(lp.t,0),0,0,r.name,0," \
    "IFNULL((SELECT at FROM opened WHERE kind=5 AND id=r.name),0) FROM" \
    " (SELECT pk,name,n,added_max AS ad FROM " src " UNION ALL SELECT pk,name,0,0 FROM ao) r" \
    " LEFT JOIN (SELECT sp.pk AS pk,MAX(lr.t) AS t FROM lr JOIN artist_spellings sp ON sp.name=lr.ar GROUP BY sp.pk) lp ON lp.pk=r.pk"
#define PART_ARTIST PART_ARTIST_("artist_items")
#define PAGE_ARTIST PART_ARTIST_("(SELECT pk,name,n,added_max FROM artist_items WHERE " NAME_HAS("name") PAGE_BY("name", ""))
#define COUNT_ARTIST "SELECT 5,'',name,'',0,0,0,0,0,'',0,0 FROM artist_items UNION ALL SELECT 5,'',name,'',0,0,0,0,0,'',0,0 FROM ao"
/* Composers: the maintained table plus the Unknown composer group, like SEL_COMPOSER_LIST. */
#define PART_COMPOSER_(src) \
    "SELECT 6,c.canon,c.display,'',c.songs,0,IFNULL(lc.t,0),0,0,c.display,0," \
    "IFNULL((SELECT at FROM opened WHERE kind=6 AND id=c.canon),0) FROM " src " c LEFT JOIN lc ON lc.canon=c.canon" PART_COMPOSER_UNKNOWN
/* I1395: Artists and Composers are one sidebar entry. With artists in the same read, a composer who is also an artist (same
 * sel_person key, 8C4F) is left out, so the person is listed once (its artist row opens the artist page, which lists the union).
 * shortcut: the row shows the artist song count, not the union count; count both if Johan asks for it. */
#define COMPOSER_NOT_ARTIST "IFNULL(pk,canon) NOT IN (SELECT pk FROM artist_items)"
#define PART_COMPOSER PART_COMPOSER_("composers")
#define PART_COMPOSER_MERGED PART_COMPOSER_("(SELECT * FROM composers WHERE " COMPOSER_NOT_ARTIST ")")
#define PAGE_COMPOSER PART_COMPOSER_("(SELECT * FROM composers WHERE " NAME_HAS("display") PAGE_BY("display", ""))
#define PAGE_COMPOSER_MERGED \
    PART_COMPOSER_("(SELECT * FROM composers WHERE " COMPOSER_NOT_ARTIST " AND " NAME_HAS("display") PAGE_BY("display", ""))
#define COUNT_COMPOSER "SELECT 6,'',display,'',0,0,0,0,0,'',0,0 FROM composers" PART_COMPOSER_UNKNOWN
#define COUNT_COMPOSER_MERGED COUNT_COMPOSER_HEAD " WHERE " COMPOSER_NOT_ARTIST PART_COMPOSER_UNKNOWN
#define COUNT_COMPOSER_HEAD "SELECT 6,'',display,'',0,0,0,0,0,'',0,0 FROM composers"
#define PART_COMPOSER_UNKNOWN \
    " UNION ALL SELECT 6,'" SEL_COMPOSER_UNKNOWN_CANON "','" SEL_COMPOSER_UNKNOWN_DISPLAY "','',n,0,0,0,0,'~',1," \
    "IFNULL((SELECT at FROM opened WHERE kind=6 AND id='" SEL_COMPOSER_UNKNOWN_CANON "'),0)" \
    " FROM composer_unknown WHERE n>0"
/* Sources: every registered source (the reg helper table), with 0 songs too, so a source that never synced can be opened and
 * synced (I678m), plus a source that still owns songs after its plugin went. The Local Files pinned row stands for 'local'. */
#define PART_SOURCE \
    "SELECT 7,r.id,r.id,'',IFNULL(s.n,0),0,IFNULL(ls.t,0),0,0,r.id,0," \
    "IFNULL((SELECT at FROM opened WHERE kind=7 AND id=r.id),0) FROM" \
    " (SELECT id FROM reg WHERE po=0 UNION SELECT source FROM source_songs WHERE n>0 AND source NOT IN (SELECT id FROM reg WHERE po=1)) r" \
    " LEFT JOIN source_songs s ON s.source=r.id LEFT JOIN ls ON ls.source=r.id WHERE r.id<>'local'"

/* I1394: the song formats of the whole library with their counts, most songs first (sort column 10 is a zero-padded inverse count
 * so the shared order by kind, then column 10, keeps that order). SNAPPY-ITEMS-PAGED-8C4F: format_items (schema v37), no songs scan. */
#define PART_FORMAT \
    "SELECT 8,f.format,f.format,'',f.n,0,0,0,0,printf('%010d',1000000000-f.n),0," \
    "IFNULL((SELECT at FROM opened WHERE kind=8 AND id=f.format),0) FROM" \
    " format_items f"

/* I1392d: the genres of the songs every list can show (source_songs restricts to the same sources the genre page lists), most songs
 * first like PART_FORMAT. genre<>'' (not IFNULL) so the partial index songs_genre (V33) qualifies: one covering scan, no table lookups.
 * +source: without stats the planner took the IN on source as a seek through songs_source_path plus a temp b-tree group-by. */
#define PART_GENRE \
    "SELECT 10,g.genre,g.genre,'',g.n,0,0,0,0,printf('%010d',1000000000-g.n),0," \
    "IFNULL((SELECT at FROM opened WHERE kind=10 AND id=g.genre),0) FROM" \
    " gn g"

/* RADIO-CHIP-D4F7, RADIO-CHIP-8C4F: the Radio chip lists one row, the Radio Browser source (kind 7) when it is registered; Modules.pl
 * Radio is a station inside it (engine drill_radio_rows, sel_radio_station_in). The auto-made Radios list is no row anywhere; the user's Streams list is a
 * Playlists row (STREAMS-PLAYLIST-8C4F), not a Radio row (Johan 2026-12-07: "we only need the radio browser with modules.pl radio added to it"). */
#define PART_RADIO \
    "SELECT 7,r.id,r.id,'',IFNULL((SELECT n FROM source_songs WHERE source=r.id),0),0,0,0,0,r.id,0," \
    "IFNULL((SELECT at FROM opened WHERE kind=7 AND id=r.id),0) FROM reg r WHERE r.id='radiobrowser'"

static const char* const k_part[SEL_LIB_ITEM_KINDS] = {PART_LIKED,  PART_RECENT, PART_LOCAL,    PART_PLAYLIST, PART_ALBUM,
                                                       PART_ARTIST, PART_COMPOSER, PART_SOURCE, PART_FORMAT, PART_RADIO,
                                                       PART_GENRE};
/* The page read's parts: the bulk kinds take their top ?4 rows (PAGE_*); the small kinds are the full parts. */
static const char* const k_page[SEL_LIB_ITEM_KINDS] = {PART_LIKED,  PART_RECENT, PART_LOCAL,    PART_PLAYLIST, PAGE_ALBUM,
                                                       PAGE_ARTIST, PAGE_COMPOSER, PART_SOURCE, PART_FORMAT, PART_RADIO,
                                                       PART_GENRE};
/* The total's parts: the same rows (and names, for the filter) as k_part, the bulk kinds read narrow from their tables. */
static const char* const k_count[SEL_LIB_ITEM_KINDS] = {PART_LIKED,   PART_RECENT,    PART_LOCAL,  PART_PLAYLIST, COUNT_ALBUM,
                                                        COUNT_ARTIST, COUNT_COMPOSER, PART_SOURCE, PART_FORMAT,   PART_RADIO,
                                                        PART_GENRE};

/* Helper tables the parts join (a CTE nobody reads costs nothing). I787: the history joins are CROSS JOINs, which fixes the loop
 * order: history (a few thousand rows) drives and songs is probed by its unique key. Left to the planner it walked the whole songs
 * table through songs_artist_added and probed history per song (10 s on 594 520 songs). SNAPPY-ITEMS-PAGED-8C4F: the sa and sr song
 * aggregates went; the parts read the v37 summary tables. */
#define CTE_LA \
    "la AS (SELECT s.album AS al, NULLIF(s.artist,'') AS ar, MAX(h.played_at) AS t FROM history h CROSS JOIN songs s ON s.key=h.key" \
    " GROUP BY s.album, NULLIF(s.artist,''))"
#define CTE_LR \
    "lr AS (SELECT s.artist AS ar, MAX(h.played_at) AS t FROM history h CROSS JOIN songs s ON s.key=h.key WHERE s.artist<>''" \
    " GROUP BY s.artist)"
#define CTE_LC \
    "lc AS (SELECT c.canon AS canon, MAX(h.played_at) AS t FROM history h CROSS JOIN song_composers c ON c.song_key=h.key GROUP BY c.canon)"
#define CTE_LS \
    "ls AS (SELECT s.source AS source, MAX(h.played_at) AS t FROM history h CROSS JOIN songs s ON s.key=h.key GROUP BY s.source)"

/* The album-only artists (an album artist with no song credit: few rows, 0 songs), read by the artist part and its count. */
#define CTE_AO \
    "ao(pk,name) AS (SELECT pk,MIN(artist) FROM (SELECT " PERSON_PK("artist") " AS pk,artist FROM albums WHERE artist<>''" \
    " AND artist NOT IN (SELECT name FROM artist_spellings)) WHERE pk NOT IN (SELECT pk FROM artist_items) GROUP BY pk)"
/* The genre counts, read by the genre part and its count (a CTE read twice is computed once). */
#define CTE_GN \
    "gn(genre,n) AS (SELECT genre,COUNT(*) FROM songs WHERE genre<>'' AND +source IN (SELECT source FROM source_songs)" \
    " GROUP BY genre COLLATE NOCASE)"

/* reg (bit 4) is not a constant: put_reg writes the registered source ids. */
#define CTE_COUNT 7u
#define CTE_REG 4u

static size_t put(char* sql, size_t cap, size_t n, const char* text) {
    size_t len = strlen(text);

    if (n + len + 1u > cap) return cap; /* overflow marks the statement unusable */
    memcpy(sql + n, text, len + 1u);
    return n + len;
}

/* The reg helper table: one row per registered source id. Reads the registry only; the caller half registered it. */
static size_t put_reg(char* sql, size_t cap, size_t n) {
    uint32_t i, count = sel_source_count();

    n = put(sql, cap, n, "reg(id,po) AS (SELECT 'local',0");
    for (i = 0; i < count && n < cap; i++) {
        const sel_source* src = sel_source_get(i);

        if (src == NULL) continue;
        n = put(sql, cap, n, " UNION ALL SELECT ");
        if (n < cap) {
            /* I1058, RETEST8-SRC-8C4F: po=1 marks a Playlists group (HippoPlayer). It is never a Sources row, also not once its
             * synced playlists give it source_songs rows (the HippoPlayer row with "N songs" under the Sources chip). */
            sqlite3_snprintf((int)(cap - n), sql + n, "%Q,%d", src->id, (src->flags & SEL_SOURCE_PLAYLISTS_ONLY) != 0u ? 1 : 0);
            n += strlen(sql + n);
            if (n + 1u >= cap) n = cap;
        }
    }
    return put(sql, cap, n, ")");
}

/* The parts of `mask` from `part` (k_part, k_page or k_count) joined by UNION ALL. */
static size_t put_parts(char* sql, size_t cap, size_t n, uint32_t mask, const char* const* part) {
    uint32_t k, parts = 0;

    for (k = 0; k < SEL_LIB_ITEM_KINDS; k++) {
        if (!(mask & SEL_LIB_ITEM_BIT(k))) continue;
        if (parts++ > 0u) n = put(sql, cap, n, " UNION ALL ");
        /* I1395: artists in the read drop the composers that share an artist's person key */
        if (k == SEL_LIB_ITEM_COMPOSER && (mask & SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST))) {
            n = put(sql, cap, n, part == k_page ? PAGE_COMPOSER_MERGED : part == k_count ? COUNT_COMPOSER_MERGED : PART_COMPOSER_MERGED);
        } else {
            n = put(sql, cap, n, part[k]);
        }
    }
    return n;
}

/* Builds the statement for `mask`; 0 when it does not fit or the mask names no kind. ?1 is the name filter (NULL: none). The page
 * statement (count 0) reads the window (?2 rows from ?3, ?4 = ?2 + ?3) with the total in column 13; count 3 is the same window for a
 * name filter (?4 unused); `count` 1 builds the bare total (a window past the end); count 2 every row, unfiltered and unpaged, for a
 * caller that wraps the statement (the Home shelves, HOME_T, which bind ?1 themselves: no parameter in that text). */
#define ITEMS_ORDER " ORDER BY k BETWEEN 4 AND 6, CASE k WHEN 6 THEN 5 ELSE k END, sn COLLATE NOCASE, ti LIMIT ?2 OFFSET ?3"
static int build_sql(uint32_t mask, int count, char* sql, size_t cap) {
    static const char* const cte[CTE_COUNT] = {CTE_LA, CTE_LR, CTE_LC, CTE_LS, NULL, CTE_AO, CTE_GN};
    /* bit i = cte[i]: albums read la, artists lr+ao, composers lc, sources ls+reg, radio reg, genres gn. */
    static const uint32_t need[SEL_LIB_ITEM_KINDS] = {0, 0, 0, 0, 0x01u, 0x22u, 0x04u, 0x18u, 0, 0x10u, 0x40u};
    uint32_t k, with = 0, i;
    size_t n = 0;

    mask &= SEL_LIB_ITEM_EVERY;
    if (mask == 0u) return 0;
    for (k = 0; k < SEL_LIB_ITEM_KINDS; k++) {
        if (mask & SEL_LIB_ITEM_BIT(k)) with |= need[k];
    }
    sql[0] = '\0';
    n = put(sql, cap, n, "WITH ");
    for (i = 0; i < CTE_COUNT; i++) {
        if (!(with & (1u << i))) continue;
        n = i == CTE_REG ? put_reg(sql, cap, n) : put(sql, cap, n, cte[i]);
        n = put(sql, cap, n, ",");
    }
    /* MAC-ARCHIVE-SIDEBAR-GONE: the rows are named (u) so the order can put the bulk kinds (albums, artists, composers: tens of
     * thousands in a big library) after the few fixed-size ones (pinned, playlists, sources, formats, radio). A capped read (the
     * sidebar reads at most SIDE_LIB_CEIL rows) then cuts only bulk rows; ordered by kind alone it cut every source row behind
     * 36k artists. A UI that shows the kinds in kind order puts the bulk block back in place (desktop side_lib_kind_order). */
    if (count != 1) {
        n = put(sql, cap, n, "u(k,ky,nm,sb,sg,ad,lp,ar,pn,sn,ti,op) AS (");
        n = put_parts(sql, cap, n, mask, count == 0 ? k_page : k_part);
        if (count == 2) return put(sql, cap, n, ") SELECT * FROM u") < cap;
        /* CHIP-SNAPPY-8C4F: a filter leaves few rows, so one filtered pass with the window total beats the capped parts plus a
         * second (count) scan of the same names: measured 110 ms against 208 ms for "mortimer" under the Artists chip. */
        if (count == 3) return put(sql, cap, n, ") SELECT *,COUNT(*) OVER () FROM u WHERE " NAME_HAS("nm") ITEMS_ORDER) < cap;
        n = put(sql, cap, n, "),");
    }
    /* CHIP-SNAPPY-8C4F: the total counts uc, the narrow twin of u, once (a scalar subquery), not a COUNT(*) OVER () that needed
     * every row of u evaluated before the window. */
    n = put(sql, cap, n, "uc(k,ky,nm,sb,sg,ad,lp,ar,pn,sn,ti,op) AS (");
    n = put_parts(sql, cap, n, mask, k_count);
    /* I1395: artists (5) and composers (6) sort as one block by name, the one Artists list */
    /* I1551: the filter is the shown name (nm), never the key (a playlist or album id); lower() is ASCII-only, as name_holds was. */
    n = put(sql, cap, n, count ? ") SELECT COUNT(*) FROM uc WHERE " NAME_HAS("nm")
                               : ") SELECT *,(SELECT COUNT(*) FROM uc WHERE " NAME_HAS("nm") ") FROM u WHERE " NAME_HAS("nm")
                                 ITEMS_ORDER);
    return n < cap;
}

static void num(char* buf, size_t cap, sqlite3_stmt* st, int col) { snprintf(buf, cap, "%lld", (long long)sqlite3_column_int64(st, col)); }

/* I1551: ASCII case-insensitive substring test, the same rule as sel_uim_lfilter_match (no strcasestr on the Amiga libc). */
static const char* text(sqlite3_stmt* st, int col) {
    const char* t = (const char*)sqlite3_column_text(st, col);

    return t != NULL ? t : "";
}

/* 8C4F: one person, ?1 any spelling. PERSON_ARTIST_IDS: the songs whose artist folds to the same person key, or names it as one
 * comma-separated co-credit (ARTIST-ONLINE-SONGS-8C4F: amp's "Mortimer Twang,Ganja"; song_fts narrows the spellings, no songs scan). PERSON_IDS adds the person's composer credits and the exact name: the artist page is the union. */
#define PERSON_ARTIST_IDS \
    "SELECT x.id FROM song_fts CROSS JOIN songs x ON x.id=song_fts.rowid" \
    " WHERE song_fts MATCH sel_person_fts(?1) AND sel_person_in(x.artist, ?1)"
/* B39-REGRESSION-8C4F: the words of ?1's person key, one row each. A composer with the same key has the same words, so its canon
 * starts with one of them: the composer branch seeks composers(canon) per word (canon = w, or "w ..." as ' ' sorts before '!').
 * Scanning every composer through sel_person() for each artist row (stamp and format of an items read) took minutes on 77k
 * artists x 18k composers, and the sidebar kept its old Artists list the whole time ("every chip lists artists"). */
#define PERSON_WORDS \
    "WITH RECURSIVE pw(w,rest) AS (SELECT '',sel_person(?1)||' ' UNION ALL" \
    " SELECT substr(rest,1,instr(rest,' ')-1),substr(rest,instr(rest,' ')+1) FROM pw WHERE rest<>'') SELECT DISTINCT w FROM pw WHERE w<>''"
#define PERSON_IDS \
    PERSON_ARTIST_IDS \
    " UNION SELECT x.id FROM (" PERSON_WORDS ") pw CROSS JOIN composers c ON c.canon>=pw.w AND c.canon<pw.w||'!'" \
    " CROSS JOIN song_composers sc ON sc.canon=c.canon CROSS JOIN songs x ON x.key=sc.song_key" \
    " WHERE sel_person(c.canon)=sel_person(?1)" \
    " UNION SELECT id FROM songs WHERE artist=?1 COLLATE NOCASE"
/* the person's own albums: album artist is one of the person's artist spellings */
#define PERSON_OWN_ALBUM "a.artist COLLATE NOCASE IN (SELECT artist FROM songs WHERE id IN (" PERSON_ARTIST_IDS ") UNION SELECT ?1)"

/* I691c: the song paths behind one list item, one statement per kind, ?1 the item key. */
static const char* format_sql(uint32_t kind) {
    switch (kind) {
    case SEL_LIB_ITEM_ALBUM:
        return "SELECT s.path FROM songs s JOIN albums a ON a.id=CAST(?1 AS INTEGER) AND s.album IS a.name AND NULLIF(s.artist,'') IS a.artist";
    case SEL_LIB_ITEM_ARTIST: return "SELECT path FROM songs WHERE id IN (" PERSON_IDS ")";
    case SEL_LIB_ITEM_COMPOSER: /* I787: two branches; a CASE in one WHERE made every composer scan the whole songs table (600 000 rows each) */
        return "SELECT s.path FROM songs s WHERE ?1='" SEL_COMPOSER_UNKNOWN_CANON "' AND NOT EXISTS"
               " (SELECT 1 FROM song_composers c WHERE c.song_key=s.key)"
               " UNION ALL SELECT s.path FROM song_composers c JOIN songs s ON s.key=c.song_key WHERE c.canon=?1 AND ?1<>'" SEL_COMPOSER_UNKNOWN_CANON "'";
    case SEL_LIB_ITEM_PLAYLIST:
        /* I1291: the entry keys, the very strings the playlist page tallies for its hero cover (desktop_ui pls_key): a tile and its page
         * name one family. The songs.path behind a key can carry another extension (non-local sources), and a key without a songs row counts too. */
        return "SELECT e.key FROM playlist_entries e WHERE e.playlist_id=CAST(?1 AS INTEGER)";
    case SEL_LIB_ITEM_LIKED: /* I1193: liked drives the join. Without ANALYZE statistics the planner scanned all of songs (600 000 rows, 5-8 s cold on the real library)
     * to probe three liked rows; CROSS JOIN pins the order. */
    return "SELECT s.path FROM ratings l CROSS JOIN songs s ON s.key=l.key WHERE l.rating>=4";
    case SEL_LIB_ITEM_RECENT: return "SELECT s.path FROM songs s WHERE s.key IN (SELECT key FROM history)";
    case SEL_LIB_ITEM_LOCAL: return "SELECT path FROM songs WHERE source='local'";
    case SEL_LIB_ITEM_SOURCE: return "SELECT path FROM songs WHERE source=?1";
    case SEL_LIB_ITEM_GENRE: /* I1392d: songs_genre seek, the same set the genre page lists */
        return "SELECT path FROM songs WHERE genre<>'' AND genre=?1 COLLATE NOCASE AND source IN (SELECT source FROM source_songs)";
    default: return NULL;
    }
}

static unsigned long g_majority_scans; /* I838 sentinel: song scans run by sel_db_majority_format */

unsigned long sel_db_majority_scans(void) { return g_majority_scans; }

void sel_db_majority_format(sqlite3* db, uint32_t kind, const char* key, char* out, size_t cap) {
    const char* q = format_sql(kind);
    sqlite3_stmt* st = NULL;
    sel_platform_family_tally t;

    out[0] = '\0';
    if (kind == SEL_LIB_ITEM_FORMAT) { /* I1394: a format row is its own format, no scan */
        snprintf(out, cap, "%s", key != NULL ? key : "");
        return;
    }
    if (q == NULL || sqlite3_prepare_v2(db, q, -1, &st, NULL) != SQLITE_OK) return;
    g_majority_scans++;
    memset(&t, 0, sizeof t);
    sqlite3_bind_text(st, 1, key != NULL ? key : "", -1, SQLITE_TRANSIENT); /* a statement without ?1 ignores the range error */
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char* path = (const char*)sqlite3_column_text(st, 0);

        if (path != NULL) sel_platform_family_tally_add(&t, path);
    }
    sqlite3_finalize(st);
    sel_platform_family_tally_format(&t, out, cap);
}

/* I838: the change key of one item's song set, from maintained tables and index seeks only (no songs scan, no new trigger: I577).
 * A source (and Local) is keyed on its own source_songs count, so a write elsewhere (history, pin, opened, browse cache, another
 * source's sync) keeps its answer. A composer and a genre are keyed on their own song count. Albums and artists keep the answer in
 * their summary row (summary_fmt). Playlist, Liked and Recent have no key: their sets are small, the scan is cheap and runs each time.
 * SNAPPY-ITEMS-PAGED-8C4F: no songs generation term any more (it moved on every sync, so every shown row rescanned after one).
 * shortcut: a retag that keeps a composer's or genre's song count keeps its cached format; add a per-item change stamp if that shows. */
static const char* stamp_sql(uint32_t kind) {
    switch (kind) {
    case SEL_LIB_ITEM_SOURCE: return "SELECT coalesce((SELECT n FROM source_songs WHERE source=?1),0)";
    case SEL_LIB_ITEM_LOCAL: return "SELECT coalesce((SELECT n FROM source_songs WHERE source='local'),0)";
    case SEL_LIB_ITEM_COMPOSER:
        return "SELECT coalesce((SELECT songs FROM composers WHERE canon=?1),(SELECT n FROM composer_unknown WHERE ?1='" SEL_COMPOSER_UNKNOWN_CANON
               "'),0)";
    case SEL_LIB_ITEM_GENRE: /* I1392d: a songs_genre index count */
        return "SELECT (SELECT count(*) FROM songs WHERE genre<>'' AND genre=?1 COLLATE NOCASE)";
    default: return NULL;
    }
}

static int64_t fmt_stamp(sqlite3* db, const char* q, const char* key) {
    sqlite3_stmt* st = NULL;
    int64_t v = -1;

    if (sqlite3_prepare_v2(db, q, -1, &st, NULL) != SQLITE_OK) return -1;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC); /* Local has no ?1: the range error is ignored */
    if (sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return v;
}

static void format_cached_at(sqlite3* db, uint32_t kind, const char* k, int64_t stamp, char* out, size_t cap) {
    sqlite3_stmt* st = NULL;
    int hit = 0;

    if (stamp < 0) {
        sel_db_majority_format(db, kind, k, out, cap);
        return;
    }
    if (sqlite3_prepare_v2(db, "SELECT fmt FROM item_formats WHERE kind=?1 AND key=?2 AND stamp=?3", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int(st, 1, (int)kind);
        sqlite3_bind_text(st, 2, k, -1, SQLITE_STATIC);
        sqlite3_bind_int64(st, 3, stamp);
        if (sqlite3_step(st) == SQLITE_ROW) {
            snprintf(out, cap, "%s", text(st, 0));
            hit = 1;
        }
        sqlite3_finalize(st);
    }
    if (hit) return;
    sel_db_majority_format(db, kind, k, out, cap);
    if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO item_formats(kind, key, stamp, fmt) VALUES(?1, ?2, ?3, ?4)", -1, &st, NULL) ==
        SQLITE_OK) {
        sqlite3_bind_int(st, 1, (int)kind);
        sqlite3_bind_text(st, 2, k, -1, SQLITE_STATIC);
        sqlite3_bind_int64(st, 3, stamp);
        sqlite3_bind_text(st, 4, out, -1, SQLITE_STATIC);
        (void)sqlite3_step(st); /* a busy or read-only database only loses the stored answer */
        sqlite3_finalize(st);
    }
}

/* SNAPPY-ITEMS-PAGED-8C4F: an album or artist keeps its majority format in its summary row (album_items.fmt, artist_items.fmt, schema
 * v37). The songs triggers set it NULL when the row's songs change, so NULL is the only miss: scan once and store. 0 = no summary row
 * (an album with no songs, an album-only artist, an artist spelling not settled yet): the caller scans without storing. */
static int summary_fmt(sqlite3* db, uint32_t kind, const char* k, char* out, size_t cap) {
    static const char* const get[2] = {"SELECT ai.fmt,ai.name,ai.artist_key FROM albums a JOIN album_items ai ON ai.name=a.name"
                                       " AND ai.artist_key=IFNULL(a.artist,'') WHERE a.id=CAST(?1 AS INTEGER)",
                                       "SELECT fmt,pk,'' FROM artist_items WHERE pk=(SELECT pk FROM artist_spellings WHERE name=?1)"};
    static const char* const set[2] = {"UPDATE album_items SET fmt=?1 WHERE name=?2 AND artist_key=?3", "UPDATE artist_items SET fmt=?1 WHERE pk=?2"};
    const int a = kind == SEL_LIB_ITEM_ARTIST;
    sqlite3_stmt *st = NULL, *up = NULL;
    int found = 0;

    if (sqlite3_prepare_v2(db, get[a], -1, &st, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(st, 1, k, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        if (sqlite3_column_type(st, 0) != SQLITE_NULL) {
            snprintf(out, cap, "%s", text(st, 0));
        } else {
            sel_db_majority_format(db, kind, k, out, cap);
            if (sqlite3_prepare_v2(db, set[a], -1, &up, NULL) == SQLITE_OK) {
                sqlite3_bind_text(up, 1, out, -1, SQLITE_STATIC);
                sqlite3_bind_text(up, 2, text(st, 1), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(up, 3, text(st, 2), -1, SQLITE_TRANSIENT); /* the artist statement has no ?3: the range error is ignored */
                (void)sqlite3_step(up); /* a busy or read-only database only loses the stored answer */
            }
            sqlite3_finalize(up);
        }
    }
    sqlite3_finalize(st);
    return found;
}

void sel_db_majority_format_cached(sqlite3* db, uint32_t kind, const char* key, char* out, size_t cap) {
    const char* k = key != NULL ? key : "";
    const char* q = stamp_sql(kind);

    if (kind == SEL_LIB_ITEM_ALBUM || kind == SEL_LIB_ITEM_ARTIST) {
        if (!summary_fmt(db, kind, k, out, cap)) sel_db_majority_format(db, kind, k, out, cap);
        return;
    }
    format_cached_at(db, kind, k, q != NULL ? fmt_stamp(db, q, k) : -1, out, cap);
}

void sel_library_items_cancel(sel_library* lib, int on) {
    if (lib != NULL) __atomic_store_n(&lib->items_cancel, on ? 1u : 0u, __ATOMIC_RELEASE);
}

static int items_stop(void* arg) { /* sqlite3 progress handler: non-zero ends the statement with SQLITE_INTERRUPT */
    return (int)__atomic_load_n(&((sel_library*)arg)->items_cancel, __ATOMIC_ACQUIRE);
}

int sel_library_items_op(sel_library* lib, const sel_genre_op* op, int* found, int64_t* id) {
    /* B39-REGRESSION-8C4F: the All mask with the person dedupe (cc7b6ac91) and every registered source in reg
       passed 4096 bytes, so build_sql failed and the sidebar read nothing; home shelves size theirs alike */
    char sql[8192];
    sqlite3_stmt* st = NULL;
    int64_t total = -1;
    const char* filter = op->value != NULL && op->value[0] != '\0' ? op->value : NULL;
    int rc;

    *found = 0;
    *id = 0;
    if (op->row == NULL) return SQLITE_MISUSE;
    if (!build_sql(op->mask, filter != NULL ? 3 : 0, sql, sizeof sql)) {
        sel_library_trace(lib->host, "library items sql too long, mask", (int)op->mask); /* never a silent failure */
        return SQLITE_MISUSE;
    }
#if !defined(__amigaos__) && !defined(AMIGA)
    {   /* I787 test knob: a slow query for the dui test that proves the frame does not wait on it */
        const char* slow = getenv("SELECTA_LIB_ITEMS_SLOW_MS");
        static int slow_calls; /* worker thread only */
        const char* once = getenv("SELECTA_LIB_ITEMS_SLOW_ONCE"); /* B39-REGRESSION-8C4F: only the first read is slow */

        if (slow != NULL && atoi(slow) > 0 && (once == NULL || slow_calls++ == 0)) {
            int ms;
            for (ms = atoi(slow); ms > 0; ms -= 10) { /* the cancel ends the sleep as it ends a long query */
                if (items_stop(lib)) {
                    sel_library_trace(lib->host, "library items read cancelled, mask", (int)op->mask);
                    return SQLITE_INTERRUPT;
                }
                usleep(10000u);
            }
        }
    }
    {   /* MAC-SIDEBAR-FLASH test knob: the Nth items read fails as a busy library would (worker thread only, so a plain counter) */
        static int calls;
        const char* nth = getenv("SELECTA_LIB_ITEMS_FAIL_NTH");

        if (nth != NULL && ++calls == atoi(nth)) return SQLITE_BUSY;
    }
#endif
    /* I1560: the album part materialised sa (one row per album+artist: 90 000 on Johan's 776 227 songs), its automatic index and the
     * ORDER BY sorter in the temp database; the sorter still lives there. In memory (SQLITE_TEMP_STORE=2) those pages can never be dropped and outgrew the memsys5 heap
     * part (SQLITE_NOMEM: Albums and All showed no rows). Temp files, as the drill levels and schema.c's index builds (I787a): the temp
     * pager then recycles its cache under the soft heap limit, on the Amiga's small heaps too. */
    sqlite3_exec(lib->db, "PRAGMA temp_store=FILE", NULL, NULL, NULL);
    /* MAC-ALBUMS-SLOW: each shown row stores its format in item_formats, and the songs generation in its stamp moves on every sync, so
     * a list read after a sync writes every row again. Outside a transaction each INSERT was its own commit: two fsyncs under the
     * TRUNCATE journal, about 17 ms each on the Mac, 1.1 s for a 64-tile Albums page behind its skeletons. One savepoint makes it one
     * commit per read (nested inside a caller's transaction it only marks a point). */
    sqlite3_exec(lib->db, "SAVEPOINT items_fmt", NULL, NULL, NULL);
    /* SNAPPY-ITEMS-PAGED-8C4F: new artist spellings and composers carry pk NULL until settled (schema.c v37); the artist part and the
     * merged composer part read pk, so settle first (a few rows after a sync, none on a warm read). */
    if (op->mask & (SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER))) {
        sqlite3_exec(lib->db, SEL_SQL_SETTLE_PERSONS, NULL, NULL, NULL);
    }
    rc = sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        sqlite3_exec(lib->db, "RELEASE items_fmt", NULL, NULL, NULL);
        sqlite3_exec(lib->db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
        sel_library_trace(lib->host, "library items prepare failed, rc", rc);
        return rc;
    }
    /* B39-REGRESSION-8C4F: the All and Artists reads scan, sort and run sel_person per row for minutes on Johan's live library; the one
     * library worker (and the one engine items slot) held every later chip read behind it. A cancelled read stops within 1000 VM steps. */
    sqlite3_progress_handler(lib->db, 1000, items_stop, lib);
    if (filter != NULL) sqlite3_bind_text(st, 1, filter, -1, SQLITE_STATIC);
    sqlite3_bind_int64(st, 2, (sqlite3_int64)op->limit);
    sqlite3_bind_int64(st, 3, (sqlite3_int64)op->offset);
    sqlite3_bind_int64(st, 4, (sqlite3_int64)op->offset + (sqlite3_int64)op->limit);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        /* The progress handler only interrupts the inner per-row format scans; check the
           cancel flag per row too, so a superseded read frees the items slot at once. */
        if (__atomic_load_n(&lib->items_cancel, __ATOMIC_ACQUIRE)) { rc = SQLITE_INTERRUPT; break; }
        char kind[24], songs[24], added[24], last[24], art[24], pinned[24], opened[24];
        char fmt[16];
        const char* f[11];

        total = sqlite3_column_int64(st, 12);
        num(kind, sizeof kind, st, 0);
        num(songs, sizeof songs, st, 4);
        num(added, sizeof added, st, 5);
        num(last, sizeof last, st, 6);
        num(art, sizeof art, st, 7);
        num(pinned, sizeof pinned, st, 8);
        num(opened, sizeof opened, st, 11);
        f[0] = kind;
        f[1] = text(st, 1);
        f[2] = text(st, 2);
        f[3] = text(st, 3);
        f[4] = songs;
        f[5] = added;
        f[6] = last;
        f[7] = art;
        f[8] = pinned;
        f[9] = opened;
        sel_db_majority_format_cached(lib->db, (uint32_t)sqlite3_column_int(st, 0), text(st, 1), fmt, sizeof fmt);
        f[10] = fmt;
        (void)op->row(op->row_ctx, f);
    }
    sqlite3_finalize(st);
    st = NULL;
    if (rc == SQLITE_DONE && total < 0) { /* an empty window (past the end, or limit 0): the total alone */
        total = 0;
        if (!build_sql(op->mask, 1, sql, sizeof sql) || sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL) != SQLITE_OK) {
            rc = SQLITE_MISUSE;
        } else {
            if (filter != NULL) sqlite3_bind_text(st, 1, filter, -1, SQLITE_STATIC);
            rc = sqlite3_step(st);
            if (rc == SQLITE_ROW) {
                total = sqlite3_column_int64(st, 0);
                rc = SQLITE_DONE;
            }
        }
    }
    sqlite3_progress_handler(lib->db, 0, NULL, NULL);
    sqlite3_finalize(st); /* NULL-safe */
    sel_library_cache_release(lib, "RELEASE items_fmt"); /* the stored formats are a cache: kept on a failed read too */
    sqlite3_exec(lib->db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
    if (rc != SQLITE_DONE) {
        sel_library_trace(lib->host, "library items step failed, rc", rc); /* I1560: a failed read is not an empty library */
        return rc;
    }
    *id = total;
    *found = 1;
    return SQLITE_OK;
}

/* ---- caller half ---- */

typedef struct items_sink {
    sel_library_item* out;
    uint32_t n, max;
} items_sink;

static void copy_text(char* dst, size_t cap, const char* src) { snprintf(dst, cap, "%s", src != NULL ? src : ""); }

static int items_row(void* ctx, const char* const* f) {
    items_sink* k = ctx;
    sel_library_item* it;

    if (k->n >= k->max) return 1;
    it = &k->out[k->n++];
    it->kind = (unsigned)strtoul(f[0], NULL, 10);
    copy_text(it->key, sizeof it->key, f[1]);
    copy_text(it->name, sizeof it->name, f[2]);
    copy_text(it->sub, sizeof it->sub, f[3]);
    it->songs = (unsigned)strtoul(f[4], NULL, 10);
    it->added = (unsigned)strtoul(f[5], NULL, 10);
    it->last_played = (unsigned)strtoul(f[6], NULL, 10);
    it->art_id = (unsigned)strtoul(f[7], NULL, 10);
    it->pinned = f[8][0] == '1';
    it->opened = (unsigned)strtoul(f[9], NULL, 10);
    copy_text(it->format, sizeof it->format, f[10]);
    return 0;
}

int sel_library_items(sel_library* lib, uint32_t kind_mask, uint32_t offset, sel_library_item* out, uint32_t max, uint32_t* total) {
    return sel_library_items_match(lib, kind_mask, offset, out, max, total, NULL);
}

int sel_library_items_match(sel_library* lib, uint32_t kind_mask, uint32_t offset, sel_library_item* out, uint32_t max, uint32_t* total,
                            const char* match) {
    items_sink k;
    sel_genre_op op;
    int64_t rows = 0;

    if (total != NULL) *total = 0;
    if (lib == NULL || out == NULL) return -1;
    k.out = out;
    k.n = 0;
    k.max = max;
    sel_source_register_builtin(); /* the worker's reg table reads the registry; register on this thread first */
    memset(&op, 0, sizeof op);
    op.op = SEL_LIBRARY_ITEMS;
    op.mask = kind_mask;
    op.offset = offset;
    op.limit = max;
    op.value = match != NULL && match[0] != '\0' ? match : NULL;
    op.row = items_row;
    op.row_ctx = &k;
    {
        int rc = sel_genre_call(lib, &op, &rows);

        if (rc < 0) return rc; /* MAC-SIDEBAR-FLASH: the negated SQLite code, so the engine can log why the read failed */
    }
    if (total != NULL) *total = (uint32_t)rows;
    return (int)k.n;
}

/* ---- I678f: the lists of a collection page (design doc section 8) ----
 * One statement per (kind, shelf). Every statement returns the five columns key, name, artist, year, number and binds the item key as ?1. */
#define PLAYS "(SELECT COUNT(*) FROM history h WHERE h.key=s.key AND h.skipped=0)"
#define SONG_COLS "SELECT s.key,IFNULL(s.name,''),IFNULL(s.artist,''),IFNULL(s.album,'')," PLAYS ",s.added,IFNULL(s.duration_ms,0),IFNULL(s.genre,'') FROM (SELECT * FROM songs WHERE ?9 OR dup_of IS NULL) s"
#define ALBUM_COLS \
    "SELECT CAST(a.id AS TEXT),a.name,IFNULL(a.artist,''),IFNULL(a.year,0)," \
    "(SELECT COUNT(*) FROM songs s WHERE s.album IS a.name AND NULLIF(s.artist,'') IS a.artist) FROM albums a"
/* RADIO-DBLCLICK-8C4F: name..genre of a key `k` LEFT JOINed to songs `s`. A missing row of an online key (a station a sync pruned)
 * is named from the key's last path part and its artist reads Offline; a bare local playlist path keeps the old empty columns.
 * RADIO-OFFLINE-VISIBLE-8C4F: a key that failed to play SEL_OFFLINE_FAILS times in a row (sel_library_play_result) reads Offline too. */
#define KEY_TAIL(k) "replace(" k ",rtrim(" k ",replace(" k ",'/','')),'')"
#define OFFLINE_COLS(k)                                                                                                     \
    "IFNULL(s.name,CASE WHEN " k " LIKE '%:%' AND " k " NOT LIKE 'local:%' THEN " KEY_TAIL(k) " ELSE '' END),"           \
    "CASE WHEN (SELECT CAST(o.value AS INTEGER) FROM stickers o WHERE o.key=" k " AND o.name='" SEL_STICKER_OFFLINE_FAILS "')>="       \
    SEL_OFFLINE_FAILS_SQL " THEN 'Offline' ELSE "                                                                       \
    "CASE WHEN s.key IS NULL AND " k " LIKE '%:%' AND " k " NOT LIKE 'local:%' THEN 'Offline' ELSE IFNULL(s.artist,'') END END,IFNULL(s.album,''),"  \
    "(SELECT COUNT(*) FROM history h WHERE h.key IN (" k ",'local:'||" k ") AND h.skipped=0),IFNULL(s.added,0),IFNULL(s.duration_ms,0),IFNULL(s.genre,'')"
#define BY_PLAYS " ORDER BY 5 DESC, 2 COLLATE NOCASE, s.id"
#define NEWEST " ORDER BY IFNULL(a.year,0) DESC, a.name COLLATE NOCASE, a.id"

static const char* collection_sql(uint32_t kind, uint32_t shelf) {
    switch (shelf) {
    case SEL_COLL_SONGS:
        if (kind == SEL_LIB_ITEM_ALBUM) {
            return SONG_COLS " JOIN albums a ON a.id=CAST(?1 AS INTEGER) AND s.album IS a.name AND NULLIF(s.artist,'') IS a.artist ORDER BY s.id";
        }
        if (kind == SEL_LIB_ITEM_ARTIST) return SONG_COLS " WHERE s.id IN (" PERSON_IDS ")" BY_PLAYS; /* 8C4F: artist and composer songs, one list */
        if (kind == SEL_LIB_ITEM_COMPOSER) {
            return SONG_COLS " WHERE CASE WHEN ?1='" SEL_COMPOSER_UNKNOWN_CANON "' THEN NOT EXISTS"
                             " (SELECT 1 FROM song_composers c WHERE c.song_key=s.key)"
                             " ELSE s.key IN (SELECT song_key FROM song_composers WHERE canon=?1) END" BY_PLAYS;
        }
        if (kind == SEL_LIB_ITEM_LIKED) {
            /* I1193: seek songs by rated key, no songs scan; I1432: Top Rated, 5 stars first. RADIO-DBLCLICK-8C4F: a rated online song
             * whose row a sync pruned stays, named from its key and marked Offline; a later sync that lists it again links it back. */
            return "SELECT r.key," OFFLINE_COLS("r.key") " FROM ratings r LEFT JOIN (SELECT * FROM songs WHERE ?9 OR dup_of IS NULL) s ON s.key=r.key"
                   " WHERE r.rating>=4 AND (s.key IS NOT NULL OR (r.key NOT LIKE 'local:%' AND NOT EXISTS (SELECT 1 FROM songs x WHERE x.key=r.key)))"
                   " ORDER BY r.rating DESC, s.id IS NULL, s.id";
        }
        if (kind == SEL_LIB_ITEM_RECENT) { /* I678g: newest play first; the number column is the time of the last play, not a play count */
            return "SELECT s.key,IFNULL(s.name,''),IFNULL(s.artist,''),IFNULL(s.album,''),h.t FROM songs s"
                   " JOIN (SELECT key, MAX(played_at) AS t FROM history GROUP BY key) h ON h.key=s.key ORDER BY h.t DESC, s.id";
        }
        if (kind == SEL_LIB_ITEM_LOCAL) return SONG_COLS " WHERE s.source='local' ORDER BY s.id";
        if (kind == SEL_LIB_ITEM_SOURCE) return SONG_COLS " WHERE s.source=?1 ORDER BY s.id";
        /* I1394: the songs of one format across every source. The source IN list lets songs_source_format seek per source
         * (format is its second column) instead of scanning the songs table. */
        if (kind == SEL_LIB_ITEM_FORMAT) return SONG_COLS " WHERE s.source IN (SELECT source FROM source_songs) AND s.format=?1 ORDER BY s.id";
        /* I1392d: the songs of one genre across every source; genre<>'' lets the partial songs_genre index seek. */
        if (kind == SEL_LIB_ITEM_GENRE) return SONG_COLS " WHERE s.genre<>'' AND s.genre=?1 COLLATE NOCASE AND s.source IN (SELECT source FROM source_songs) ORDER BY s.id";
        if (kind == SEL_LIB_ITEM_PLAYLIST) { /* I994d3a: the entries in position order, the same columns as every song page */
            /* I994d5: an entry may hold the bare local path (PLAYLIST_ADD_SONG path); the song row is keyed local:<path> (sel_song_key_of), as song_briefs resolves it */
            /* I994d4: LEFT JOIN: an entry whose song is not (yet) a library row stays on the page, as the old key read showed it */
            /* RADIO-DBLCLICK-8C4F: an online entry whose song a sync pruned shows its key's name and Offline (OFFLINE_COLS) */
            return "SELECT pe.key," OFFLINE_COLS("pe.key") " FROM playlist_entries pe LEFT JOIN songs s ON s.key IN (pe.key,'local:'||pe.key) WHERE pe.playlist_id=CAST(?1 AS INTEGER) ORDER BY pe.pos";
        }
        return NULL;
    case SEL_COLL_ALBUMS: return kind == SEL_LIB_ITEM_ARTIST ? ALBUM_COLS " WHERE " PERSON_OWN_ALBUM NEWEST : NULL;
    case SEL_COLL_APPEARS:
        /* I1417s: the artist's album names come from one songs_artist_nocase seek. The old per-album EXISTS probed songs_album by
         * name for every album and filtered the artist NOCASE row by row (its index column is BINARY): 340 ms CPU, 0.6-2.4 s on the
         * real 677k-song library, run on the worker before the songs shelf, so the page sat on its skeleton. albums.name is NOT NULL. */
        return kind == SEL_LIB_ITEM_ARTIST
                   ? ALBUM_COLS " WHERE NOT IFNULL(" PERSON_OWN_ALBUM ",0) AND a.name IN (SELECT album FROM songs WHERE id IN (" PERSON_IDS "))" NEWEST
                   : NULL;
    case SEL_COLL_MORE:
        return kind == SEL_LIB_ITEM_ALBUM
                   ? ALBUM_COLS " WHERE a.id<>CAST(?1 AS INTEGER) AND IFNULL(a.artist,'')<>''"
                                " AND a.artist=(SELECT artist FROM albums WHERE id=CAST(?1 AS INTEGER))" NEWEST
                   : NULL;
    case SEL_COLL_HEAD:
        if (kind == SEL_LIB_ITEM_PLAYLIST) { /* I994d3a: the name of the playlist (the page title) */
            return "SELECT CAST(p.id AS TEXT),p.name,'',0,(SELECT COUNT(*) FROM playlist_entries e WHERE e.playlist_id=p.id)"
                   " FROM playlists p WHERE p.id=CAST(?1 AS INTEGER)";
        }
        if (kind == SEL_LIB_ITEM_ARTIST) { /* 8C4F: the display name of the person: the best artist spelling (as PART_ARTIST picks it) */
            /* exact person match, not sel_person_in: a co-credit "A,B" must never become the page title */
            return "SELECT '',x.artist,'',0,COUNT(*) FROM song_fts CROSS JOIN songs x ON x.id=song_fts.rowid"
                   " WHERE song_fts MATCH sel_person_fts(?1) AND sel_person(x.artist)=sel_person(?1)"
                   " GROUP BY x.artist ORDER BY " PERSON_PROPER("x.artist") " DESC,COUNT(*) DESC,x.artist LIMIT 1";
        }
        return kind == SEL_LIB_ITEM_ALBUM ? ALBUM_COLS " WHERE a.id=CAST(?1 AS INTEGER)" : NULL;
    case SEL_COLL_SPELLINGS:
        return kind == SEL_LIB_ITEM_COMPOSER ? "SELECT display,display,'',0,n FROM composer_spellings WHERE canon=?1 ORDER BY n DESC, display"
                                             : NULL;
    default: return NULL;
    }
}

/* I790: one level of a source page. Every statement filters on `source` and an index of schema v14 (songs_source_format,
 * songs_source_artist) and ends in LIMIT/OFFSET, so no query loads a whole source. SUM(size) is NULL until I801 fills sizes. */
#define DRILL_SONG "SELECT s.key,IFNULL(s.name,''),IFNULL(s.artist,''),IFNULL(s.album,''),0 FROM songs s"
static const char* drill_sql(uint32_t level) {
    switch (level) {
    case SEL_DRILL_FORMATS: return "SELECT IFNULL(format,''),COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 GROUP BY format ORDER BY 2 DESC LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_FORMAT_ARTISTS:
        return "SELECT IFNULL(artist,''),COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND format IS NULLIF(?2,'') GROUP BY artist"
               " ORDER BY artist COLLATE NOCASE LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_FORMAT_SONGS:
        return DRILL_SONG " WHERE s.source=?1 AND s.format IS NULLIF(?2,'') AND s.artist IS NULLIF(?3,'') ORDER BY s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_ARTISTS:
        return "SELECT IFNULL(artist,''),COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 GROUP BY artist ORDER BY artist LIMIT ?5 OFFSET ?4"; /* index order: a NOCASE sort needs a temp B-tree of every artist (435 ms on 30k artists) */
    case SEL_DRILL_ARTIST_SONGS:
        return DRILL_SONG " WHERE s.source=?1 AND s.artist IS NULLIF(?2,'') ORDER BY s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_FORMAT_SAMPLE: /* one path of the format, for the family fold: a single index seek */
        return "SELECT IFNULL(path,''),1,NULL,'','' FROM songs WHERE source=?1 AND format IS NULLIF(?2,'') LIMIT 1";
    case SEL_DRILL_ARTIST_COUNT: /* covering index songs_source_artist; 74 ms warm on 516k Modland songs, once per page open */
        return "SELECT '',COUNT(*),NULL,'','' FROM (SELECT 1 FROM songs WHERE source=?1 AND artist<>'' GROUP BY artist)";
    case SEL_DRILL_NEW:
        return "SELECT day,n,NULL,'','' FROM source_new WHERE source=?1 ORDER BY day DESC LIMIT ?5 OFFSET ?4";
    /* I1521a: every query repeats its partial index's WHERE (year>0, publisher<>'', album<>'') so the planner can use it */
    case SEL_DRILL_YEARS:
        return "SELECT year,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND year>0 GROUP BY year ORDER BY year DESC LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_YEAR_ARTISTS:
        return "SELECT IFNULL(artist,''),COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND year>0 AND year=CAST(?2 AS INTEGER)"
               " GROUP BY artist ORDER BY artist LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_YEAR_SONGS:
        return DRILL_SONG " WHERE s.source=?1 AND s.year>0 AND s.year=CAST(?2 AS INTEGER) AND s.artist IS NULLIF(?3,'')"
                          " ORDER BY s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_GROUPS:
        return "SELECT publisher,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND publisher<>'' GROUP BY publisher ORDER BY publisher LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_GROUP_SONGS:
        return DRILL_SONG " WHERE s.source=?1 AND s.publisher<>'' AND s.publisher=?2 ORDER BY s.artist, s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_ALBUMS:
        return "SELECT album,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND album<>'' GROUP BY album ORDER BY album LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_ALBUM_SONGS:
        return DRILL_SONG " WHERE s.source=?1 AND s.album<>'' AND s.album=?2 ORDER BY s.artist, s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_LETTERS: /* songs per letter by index range counts (54 range seeks); a GROUP BY over every artist took 0.5 s on 516k.
                             * I1521a-PERF: "#" is three range seeks (an OR of ranges read every song of the source), and n is
                             * MATERIALIZED: inlined, each count ran twice (WHERE songs>0 and the output). 16.4k -> 5.7k pages on modland. */
        return "WITH RECURSIVE l(c) AS (SELECT 65 UNION ALL SELECT c+1 FROM l WHERE c<90),"
               " n(name,songs) AS MATERIALIZED (SELECT '#',(SELECT COUNT(*) FROM songs WHERE source=?1 AND artist>'' AND artist<'A')"
               "+(SELECT COUNT(*) FROM songs WHERE source=?1 AND artist>='[' AND artist<'a')+(SELECT COUNT(*) FROM songs WHERE source=?1 AND artist>='{')"
               " UNION ALL SELECT char(c),(SELECT COUNT(*) FROM songs WHERE source=?1 AND artist>=char(c) AND artist<char(c+1))"
               "+(SELECT COUNT(*) FROM songs WHERE source=?1 AND artist>=char(c+32) AND artist<char(c+33)) FROM l)"
               " SELECT name,songs,NULL,'','' FROM n WHERE songs>0 LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_LETTER_ARTISTS: /* two (or for "#" three) index ranges; upper case sorts before lower case, so the union is in artist order */
        return "SELECT * FROM (SELECT artist,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND artist<>''"
               " AND artist>=CASE WHEN ?2='#' THEN '' ELSE upper(?2) END AND artist<CASE WHEN ?2='#' THEN 'A' ELSE char(unicode(upper(?2))+1) END GROUP BY artist"
               " UNION ALL SELECT artist,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1"
               " AND artist>=CASE WHEN ?2='#' THEN '[' ELSE lower(?2) END AND artist<CASE WHEN ?2='#' THEN 'a' ELSE char(unicode(lower(?2))+1) END GROUP BY artist"
               " UNION ALL SELECT artist,COUNT(*),SUM(size),'','' FROM songs WHERE source=?1 AND ?2='#' AND artist>='{' GROUP BY artist)"
               " ORDER BY 1 LIMIT ?5 OFFSET ?4";
    /* I1521a-CHIPDRILL: chips are the stickers "chip.<Name>" (value = clock Hz) of local scans; the label is the name minus "chip.".
     * I1521a-DRILLFIX: CROSS JOIN pins stickers_name (V30) as the outer loop, already in name order. Left to the planner, the chip
     * list walked every song of the source and grouped in a temp b-tree: 600k songs, 300 ms CPU and SQLITE_NOMEM on the a060 heap. */
    case SEL_DRILL_CHIPS:
        return "SELECT substr(k.name,6),COUNT(*),SUM(s.size),'','' FROM stickers k CROSS JOIN songs s ON s.key=k.key"
               " WHERE s.source=?1 AND k.name GLOB 'chip.?*' GROUP BY k.name ORDER BY 2 DESC, 1 LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_CHIP_ARTISTS:
        return "SELECT IFNULL(s.artist,''),COUNT(*),SUM(s.size),'','' FROM stickers k JOIN songs s ON s.key=k.key"
               " WHERE s.source=?1 AND k.name='chip.'||?2 GROUP BY s.artist ORDER BY s.artist LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_CHIP_SONGS:
        return DRILL_SONG " JOIN stickers k ON k.key=s.key WHERE s.source=?1 AND k.name='chip.'||?2 AND s.artist IS NULLIF(?3,'')"
                          " ORDER BY s.name COLLATE NOCASE, s.id LIMIT ?5 OFFSET ?4";
    case SEL_DRILL_FACETS: /* one distinct scan of each partial index; an empty index costs one seek. I1521a-DRILLFIX: the chips count
                            * stops at the first song of the source per chip name (9 ms; the full join was 110 ms on 109k stickers). */
        return "SELECT 'years',(SELECT COUNT(*) FROM (SELECT 1 FROM songs WHERE source=?1 AND year>0 GROUP BY year)),NULL,'',''"
               " UNION ALL SELECT 'groups',(SELECT COUNT(*) FROM (SELECT 1 FROM songs WHERE source=?1 AND publisher<>'' GROUP BY publisher)),NULL,'',''"
               " UNION ALL SELECT 'albums',(SELECT COUNT(*) FROM (SELECT 1 FROM songs WHERE source=?1 AND album<>'' GROUP BY album)),NULL,'',''"
               " UNION ALL SELECT 'chips',(SELECT COUNT(*) FROM (SELECT DISTINCT name FROM stickers WHERE name GLOB 'chip.?*') n"
               " WHERE EXISTS(SELECT 1 FROM stickers k CROSS JOIN songs s ON s.key=k.key WHERE k.name=n.name AND s.source=?1)),NULL,'',''";
    default: return NULL;
    }
}

static int drill_song_level(uint32_t level) {
    return level == SEL_DRILL_FORMAT_SONGS || level == SEL_DRILL_ARTIST_SONGS || level == SEL_DRILL_YEAR_SONGS ||
           level == SEL_DRILL_GROUP_SONGS || level == SEL_DRILL_ALBUM_SONGS || level == SEL_DRILL_CHIP_SONGS;
}

/* I1521a: source "*a,b,c" (All sources) = the level over every listed source. Rewrites each `source=?1` of the level's SQL to
 * `source IN ('a','b','c')` (each name %Q-quoted). Returns a sqlite3_malloc string or NULL (out of memory, empty list). */
static char* drill_all_sources(const char* sql, const char* list) {
    char* in = sqlite3_mprintf("source IN (");
    char* out;
    const char* p = list;
    const char* hit;
    int first = 1;

    while (in != NULL && *p != '\0') {
        const char* comma = strchr(p, ',');
        int n = comma != NULL ? (int)(comma - p) : (int)strlen(p);
        char* next = n > 0 ? sqlite3_mprintf("%s%s%.*Q", in, first ? "" : ",", n, p) : in;

        if (next != in) {
            sqlite3_free(in);
            first = 0;
        }
        in = next;
        p += n + (comma != NULL);
    }
    if (in == NULL || first) {
        sqlite3_free(in);
        return NULL;
    }
    out = sqlite3_mprintf("");
    while (out != NULL && (hit = strstr(sql, "source=?1")) != NULL) {
        char* next = sqlite3_mprintf("%s%.*s%s)", out, (int)(hit - sql), sql, in);

        sqlite3_free(out);
        out = next;
        sql = hit + 9;
    }
    if (out != NULL) {
        char* next = sqlite3_mprintf("%s%s", out, sql);

        sqlite3_free(out);
        out = next;
    }
    sqlite3_free(in);
    return out;
}

/* I1521a: an aggregating level over several sources runs each source's own indexed GROUP BY (one UNION ALL member per source)
 * and sums the small group lists; `source IN (...)` loses the index order and sorts every song (all formats: 459 ms on 600k).
 * Only a level of one top-level SELECT .. GROUP BY .. ORDER BY <one term>: a distinct count (artist count, facets) cannot be summed.
 * NULL: not such a level, or out of memory (the caller then uses drill_all_sources). */
static char* drill_all_merge(const char* sql, const char* list) {
    const char* order = strstr(sql, " ORDER BY ");
    const char* p = list;
    char* head;
    char* out;
    size_t named;
    int first = 1;

    if (strncmp(sql, "SELECT * ", 9) == 0 || strncmp(sql, "WITH ", 5) == 0 || order == NULL || strstr(sql, " GROUP BY ") == NULL ||
        strstr(order + 10, " ORDER BY ") != NULL || strchr(order, ',') != NULL)
        return NULL;
    head = sqlite3_mprintf("%.*s", (int)(order - sql), sql);
    out = head != NULL ? sqlite3_mprintf("WITH u(c0,c1,c2,c3,c4) AS (") : NULL;
    while (out != NULL && *p != '\0') {
        const char* comma = strchr(p, ',');
        int n = comma != NULL ? (int)(comma - p) : (int)strlen(p);
        char* name = n > 0 ? sqlite3_mprintf("%.*s", n, p) : NULL;
        char* one = name != NULL ? drill_all_sources(head, name) : NULL;
        char* next = one != NULL ? sqlite3_mprintf("%s%sSELECT * FROM (%s)", out, first ? "" : " UNION ALL ", one) : NULL;

        if (n > 0) {
            sqlite3_free(out);
            out = next;
            first = 0;
        }
        sqlite3_free(name);
        sqlite3_free(one);
        p += n + (comma != NULL);
    }
    sqlite3_free(head);
    if (out == NULL || first) {
        sqlite3_free(out);
        return NULL;
    }
    named = strspn(order + 10, "abcdefghijklmnopqrstuvwxyz_"); /* a named order term is the group column, c0 of the merge */
    head = sqlite3_mprintf("%s) SELECT c0,SUM(c1),SUM(c2),'','' FROM u GROUP BY c0 ORDER BY %s%s", out, named > 0 ? "c0" : "",
                           order + 10 + named);
    sqlite3_free(out);
    return head;
}

/* key = source US level US a US b (US = 0x1f). Streams the window rows; *id = rows emitted (the sentinel the tests assert). */
static int drill_op(sel_library* lib, const sel_genre_op* op, int* found, int64_t* id) {
    char buf[1200];
    char* part[4] = {NULL, NULL, NULL, NULL};
    char* c;
    sqlite3_stmt* st = NULL;
    uint32_t level;
    const char* sql;
    int i, rc;
    int64_t total = 0;

    snprintf(buf, sizeof buf, "%s", op->key);
    part[0] = buf;
    for (i = 1, c = buf; i < 4 && (c = strchr(c, 0x1f)) != NULL; i++) {
        *c++ = '\0';
        part[i] = c;
    }
    level = part[1] != NULL ? (uint32_t)strtoul(part[1], NULL, 10) : 99u;
    sql = drill_sql(level);
    *found = 1;
    if (sql == NULL) return SQLITE_OK;
    if (part[0][0] == '*') {
        char* all = drill_all_merge(sql, part[0] + 1);

        if (all == NULL) all = drill_all_sources(sql, part[0] + 1);
        if (all == NULL) return SQLITE_OK; /* no source listed: an empty level */
        /* the levels left on `source IN (...)` (distinct counts, letter artists) lose the index order and sort every row; in memory
         * (SQLITE_TEMP_STORE=2) that sorter never spills and 600k songs run the heap dry (SQLITE_NOMEM). Temp files, as I787a. */
        sqlite3_exec(lib->db, "PRAGMA temp_store=FILE", NULL, NULL, NULL);
        rc = sqlite3_prepare_v2(lib->db, all, -1, &st, NULL);
        sqlite3_free(all);
    } else {
        rc = sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL);
    }
    if (rc != SQLITE_OK) {
        if (part[0][0] == '*') sqlite3_exec(lib->db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
        return rc;
    }
    sqlite3_bind_text(st, 1, part[0], -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, part[2] != NULL ? part[2] : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, part[3] != NULL ? part[3] : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 4, (sqlite3_int64)op->at);
    sqlite3_bind_int64(st, 5, op->after > 0 ? (sqlite3_int64)op->after : 1000);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        char count[24], size[24];
        const char* f[9]; /* AMINET-CRASH-8C4F: SEL_COLLECTION rows are 9 fields (row_fields, genre.c); f[8] was read past the array */

        num(count, sizeof count, st, 1);
        if (drill_song_level(level)) {
            f[0] = text(st, 0); f[1] = text(st, 1); f[2] = text(st, 2); f[3] = text(st, 3); f[4] = count; /* count column is 0 here */
        } else {
            if (sqlite3_column_type(st, 2) == SQLITE_NULL) size[0] = '\0'; else num(size, sizeof size, st, 2);
            f[0] = text(st, 0); f[1] = count; f[2] = size; f[3] = ""; f[4] = "";
        }
        f[5] = "";
        f[6] = f[7] = "0"; /* I994d1: drill song rows carry no sort keys (a drill page has no order) */
        f[8] = ""; /* I1392g: no genre on a drill row */
        total++;
        (void)op->row(op->row_ctx, f);
    }
    sqlite3_finalize(st);
    if (part[0][0] == '*') sqlite3_exec(lib->db, "PRAGMA temp_store=DEFAULT", NULL, NULL, NULL);
    if (rc != SQLITE_DONE) return rc;
    *id = total;
    return SQLITE_OK;
}

/* I1521a: the song filter of one browse node for the scope radio. `facet` names the drill kind ("" = the whole source); ?2 = value,
 * ?3 = artist ("" = any). Each filter repeats its index's WHERE so the count and the OFFSET pick walk one index range. NULL: unknown facet. */
static const char* drill_scope_where(const char* facet) {
    if (facet[0] == '\0') return "source=?1";
    if (strcmp(facet, "format") == 0) return "source=?1 AND format IS NULLIF(?2,'') AND (?3='' OR artist=?3)";
    if (strcmp(facet, "artist") == 0) return "source=?1 AND artist IS NULLIF(?2,'')";
    if (strcmp(facet, "year") == 0) return "source=?1 AND year>0 AND year=CAST(?2 AS INTEGER) AND (?3='' OR artist=?3)";
    if (strcmp(facet, "group") == 0) return "source=?1 AND publisher<>'' AND publisher=?2";
    if (strcmp(facet, "album") == 0) return "source=?1 AND album<>'' AND album=?2";
    if (strcmp(facet, "chip") == 0) return "source=?1 AND key IN (SELECT key FROM stickers WHERE name='chip.'||?2) AND (?3='' OR artist=?3)";
    return NULL;
}

static sqlite3_stmt* drill_scope_prepare(sel_library* lib, const char* head, const char* where, const char* tail, const char* source,
                                         const char* value, const char* artist) {
    char* sql = sqlite3_mprintf("%s WHERE %s%s", head, where, tail);
    char* all = sql != NULL && source[0] == '*' ? drill_all_sources(sql, source + 1) : NULL;
    sqlite3_stmt* st = NULL;

    if (sql != NULL && (source[0] != '*' || all != NULL)) (void)sqlite3_prepare_v2(lib->db, all != NULL ? all : sql, -1, &st, NULL);
    sqlite3_free(sql);
    sqlite3_free(all);
    if (st != NULL) {
        sqlite3_bind_text(st, 1, source, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, value != NULL ? value : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, artist != NULL ? artist : "", -1, SQLITE_TRANSIENT);
    }
    return st;
}

int sel_library_drill_random(sel_library* lib, const char* source, const char* facet, const char* value, const char* artist, uint32_t seed,
                             uint32_t want, char* out, size_t cap) {
    const char* where;
    sqlite3_stmt* st;
    int64_t n = 0;
    uint32_t got = 0, i;
    size_t used = 0;

    if (cap == 0u) return -1;
    out[0] = '\0';
    if (lib == NULL || lib->db == NULL || source == NULL || facet == NULL || (where = drill_scope_where(facet)) == NULL) return -1;
    st = drill_scope_prepare(lib, "SELECT COUNT(*) FROM songs", where, "", source, value, artist);
    if (st == NULL) return source[0] == '*' ? 0 : -1;
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    if (n <= 0) return 0;
    if ((sqlite3_int64)want > n) want = (uint32_t)n; /* a small scope is not padded with repeats */
    st = drill_scope_prepare(lib, "SELECT key FROM songs", where, " LIMIT 1 OFFSET ?4", source, value, artist);
    if (st == NULL) return -1;
    for (i = 0; i < want; i++) {
        size_t len;
        const unsigned char* k;
        seed = seed * 1103515245u + 12345u;
        sqlite3_bind_int64(st, 4, (sqlite3_int64)((seed >> 1) % (uint64_t)n));
        if (sqlite3_step(st) == SQLITE_ROW && (k = sqlite3_column_text(st, 0)) != NULL) {
            len = strlen((const char*)k);
            if (len > 0u && used + len + 2u <= cap) {
                memcpy(out + used, k, len + 1u);
                used += len + 1u;
                got++;
            }
        }
        sqlite3_reset(st);
    }
    out[used] = '\0';
    sqlite3_finalize(st);
    return (int)got;
}

int sel_library_collection_op(sel_library* lib, const sel_genre_op* op, int* found, int64_t* id) {
    if (op->mask == SEL_COLL_DRILL && op->row != NULL && op->key != NULL) return drill_op(lib, op, found, id);
    const char* sql = collection_sql(op->offset, op->mask);
    sqlite3_stmt* st = NULL;
    int64_t total = 0;
    int rc;

    *found = 0;
    *id = 0;
    if (op->row == NULL || op->key == NULL) return SQLITE_MISUSE;
    sel_library_test_slow("SELECTA_LIB_COLLECTION_SLOW_MS"); /* I910 test knob: a slow collection query for the dui test */
    if (sql == NULL) { /* a shelf the kind does not have is an empty list */
        *found = 1;
        return SQLITE_OK;
    }
    sqlite3_exec(lib->db, "SAVEPOINT coll_fmt", NULL, NULL, NULL); /* MAC-ALBUMS-SLOW: the album rows' item_formats writes, one commit */
    rc = sqlite3_prepare_v2(lib->db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        sqlite3_exec(lib->db, "RELEASE coll_fmt", NULL, NULL, NULL);
        return rc;
    }
    sqlite3_bind_text(st, 1, op->key, -1, SQLITE_TRANSIENT);
    /* I1094c: ?9 = 1 shows every copy; a source page holds what the source holds (a statement without ?9 ignores the range error) */
    sqlite3_bind_int(st, 9, lib->hide_dups && op->offset != SEL_LIB_ITEM_SOURCE ? 0 : 1);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        char year[24], number[24];
        const char* f[9];
        char fmt[16] = "", added[24] = "0", dur[24] = "0";

        num(year, sizeof year, st, 3);
        num(number, sizeof number, st, 4);
        f[0] = text(st, 0);
        f[1] = text(st, 1);
        f[2] = text(st, 2);
        f[3] = op->mask == SEL_COLL_SONGS ? text(st, 3) : year;
        f[4] = number;
        if (op->mask == SEL_COLL_ALBUMS || op->mask == SEL_COLL_APPEARS || op->mask == SEL_COLL_MORE || (op->mask == SEL_COLL_HEAD && op->offset != SEL_LIB_ITEM_ARTIST)) {
            sel_db_majority_format_cached(lib->db, SEL_LIB_ITEM_ALBUM, f[0], fmt, sizeof fmt); /* I691c: f[0] is the album id */
        }
        f[5] = fmt;
        if (op->mask == SEL_COLL_SONGS) { /* I994d1: the sort keys of the page order (songs.added, songs.duration_ms) */
            num(added, sizeof added, st, 5);
            num(dur, sizeof dur, st, 6);
        }
        f[6] = added;
        f[7] = dur;
        f[8] = op->mask == SEL_COLL_SONGS && sqlite3_column_count(st) > 7 ? text(st, 7) : ""; /* I1392g: songs.genre, for the page's genre filter */
        total++;
        (void)op->row(op->row_ctx, f);
    }
    sqlite3_finalize(st);
    sel_library_cache_release(lib, "RELEASE coll_fmt");
    if (rc != SQLITE_DONE) return rc;
    *id = total;
    *found = 1;
    return SQLITE_OK;
}

typedef struct collection_sink {
    sel_collection_row_fn fn;
    void* ctx;
} collection_sink;

static int collection_row(void* ctx, const char* const* f) {
    collection_sink* k = ctx;

    k->fn(k->ctx, f);
    return 0;
}

/* RADIOLIST-D4F7b: a song shelf row whose entry has no songs row (a stream URL in Radios or Streams) gets the title song_briefs shows
 * (sel_radio_stream_title), so the page's sort and filter fields match the row; the Radios filter found nothing by station name.
 * RADIOS-SEED-TITLE-8C4F: OFFLINE_COLS names a missing row by its key's last path part ("listen.pls"), so that name counts as untitled. */
static int collection_song_row(void* ctx, const char* const* f) {
    const char* g[9];
    const char* tail = strrchr(f[0], '/');
    char station[128];
    int i;

    if ((f[1][0] != '\0' && (tail == NULL || strcmp(f[1], tail + 1) != 0)) || !sel_radio_stream_title(f[0], station, sizeof station)) {
        return collection_row(ctx, f);
    }
    for (i = 0; i < 9; i++) g[i] = f[i];
    g[1] = station;
    return collection_row(ctx, g);
}

int sel_library_source_drill(sel_library* lib, const char* source, uint32_t level, const char* a, const char* b, uint32_t skip,
                             uint32_t limit, sel_collection_row_fn fn, void* ctx) {
    collection_sink k;
    sel_genre_op op;
    char key[1200];
    int64_t rows = 0;

    if (lib == NULL || source == NULL || fn == NULL) return -1;
    snprintf(key, sizeof key, "%s\x1f%u\x1f%s\x1f%s", source, (unsigned)level, a != NULL ? a : "", b != NULL ? b : "");
    k.fn = fn;
    k.ctx = ctx;
    memset(&op, 0, sizeof op);
    op.op = SEL_COLLECTION;
    op.key = key;
    op.offset = SEL_LIB_ITEM_SOURCE;
    op.mask = SEL_COLL_DRILL;
    op.at = skip;
    op.after = limit;
    op.row = collection_row;
    op.row_ctx = &k;
    if (sel_genre_call(lib, &op, &rows) < 0) return -1;
    return (int)rows;
}

int sel_library_collection(sel_library* lib, uint32_t kind, const char* key, uint32_t shelf, sel_collection_row_fn fn, void* ctx) {
    collection_sink k;
    sel_genre_op op;
    int64_t rows = 0;

    if (lib == NULL || key == NULL || fn == NULL) return -1;
    k.fn = fn;
    k.ctx = ctx;
    memset(&op, 0, sizeof op);
    op.op = SEL_COLLECTION;
    op.key = key;
    op.offset = kind;
    op.mask = shelf;
    op.row = shelf == SEL_COLL_SONGS ? collection_song_row : collection_row;
    op.row_ctx = &k;
    if (sel_genre_call(lib, &op, &rows) < 0) return -1;
    return (int)rows;
}

/* ---- I678j: the item lines of the Home feed (design doc section 11) ----
 * Runs on the worker inside SEL_USER_HOME (db in hand), so it cannot call sel_library_items. It reuses build_sql: the same parts, so
 * Home and the sidebar read one source. Recency is the newer of last_played and opened, as the Recents order of section 5. */
#define HOME_T "t(k,ik,nm,sub,songs,added,lp,art,pinned,sn,tie,op)"
#define HOME_REC "MAX(lp,op)"
/* History of the item as one aggregate over its songs' history rows (albums by name and artist, composers by canon, playlists by entry);
 * `agg` is the aggregate, `cond` an extra condition on h. HOME_PLAYS counts every play, a skipped one included, as the Recents recency of
 * section 5. HOME_FIN counts finished plays only and HOME_FIN_LAST is the time of the last one: Recently Played and Your Albums use
 * these (Johan 2026-10-29; an album with only skipped plays stays on Jump Back In). */
/* I1400a: here the item's songs drive (songs_album, song_composers_canon) and history is probed by key. This runs once per item row, so
 * the I787 order (history drives) walked all of history for each of ~35 000 albums and composers: 11 s of Home on Johan's library,
 * holding the library worker while the first search waited behind it. The CTE aggregates above run once and keep history driving. */
#define HOME_HIST(agg, cond) \
    "(CASE k WHEN 4 THEN (SELECT " agg " FROM songs s CROSS JOIN history h ON h.key=s.key WHERE s.album IS nm AND s.artist IS NULLIF(sub,'')" cond ")" \
    " WHEN 6 THEN (SELECT " agg " FROM song_composers c CROSS JOIN history h ON h.key=c.song_key WHERE c.canon=ik" cond ")" \
    " WHEN 3 THEN (SELECT " agg " FROM history h JOIN playlist_entries e ON e.key=h.key WHERE e.playlist_id=CAST(ik AS INTEGER)" cond ")" \
    " ELSE 0 END)"
#define HOME_PLAYS HOME_HIST("COUNT(*)", "")
#define HOME_FIN HOME_HIST("COUNT(*)", " AND h.skipped=0")
#define HOME_FIN_LAST "COALESCE(" HOME_HIST("MAX(h.played_at)", " AND h.skipped=0") ",0)"

/* Format families of the Home chips, one place (lower-case songs.format values). Modules: tracker formats; Chiptunes: SID, AY, SAP and the
 * other chip-synth formats; Music: everything else (a song with no format included). */
#define HOME_TRACKERS "'mod','xm','it','s3m','med','mmd0','mmd1','mmd2','mmd3','stk','nst','okt','digi','dbm','far','ult','mtm','669','gtk','symmod','ahx','hvl','fc14','fc13','hip','hipc','hip7','dw','fred','bp','bp3','sid1','sid2','dm1','dm2','sfx','tfx','mc','rh'"
#define HOME_CHIPS_FMT "'sid','psid','rsid','ay','ym','sap','nsf','nsfe','spc','gbs','vgm','vgz','kss','hes','gym','pt3','pt2','stc','sqt','asc','psc','fxm','pt1','stp'"

void sel_home_chip_sql(uint32_t chip, const char* col, char* out, size_t cap) {
    switch (chip) {
    case SEL_HOME_CHIP_MODULES: snprintf(out, cap, "lower(COALESCE(%s,'')) IN (" HOME_TRACKERS ")", col); break;
    case SEL_HOME_CHIP_CHIPTUNES: snprintf(out, cap, "lower(COALESCE(%s,'')) IN (" HOME_CHIPS_FMT ")", col); break;
    case SEL_HOME_CHIP_MUSIC: snprintf(out, cap, "lower(COALESCE(%s,'')) NOT IN (" HOME_TRACKERS "," HOME_CHIPS_FMT ")", col); break;
    default: snprintf(out, cap, "1"); break;
    }
}

int sel_home_items(sqlite3* db, uint32_t shelf, uint32_t chip, uint32_t limit, sel_home_item_fn fn, void* ctx) {
    static const char* const tail[SEL_HOME_SHELVES] = {
        /* quick access: Liked Songs first, then the newest by recency */
        " WHERE (k=0 OR " HOME_REC ">0) AND %s ORDER BY (k<>0)," HOME_REC " DESC, sn COLLATE NOCASE, tie LIMIT ?1",
        /* recently played items: albums, playlists, composers with a play */
        " WHERE k IN (3,4,6) AND " HOME_FIN ">0 AND %s ORDER BY " HOME_FIN_LAST " DESC, sn COLLATE NOCASE, tie LIMIT ?1",
        /* your albums, most played first */
        " WHERE k=4 AND " HOME_FIN ">0 AND %s ORDER BY " HOME_FIN " DESC, sn COLLATE NOCASE, tie LIMIT ?1",
        /* your composers, most played first (every composer, so a library with no plays still lists them; the Unknown composer group is
         * not a composer, so a library with none has no shelf) */
        " WHERE k=6 AND ik<>'" SEL_COMPOSER_UNKNOWN_CANON "' AND %s ORDER BY " HOME_PLAYS " DESC, sn COLLATE NOCASE, tie LIMIT ?1",
        /* your playlists, most played first */
        " WHERE k=3 AND %s ORDER BY " HOME_PLAYS " DESC, sn COLLATE NOCASE, tie LIMIT ?1"};
    static const uint32_t mask[SEL_HOME_SHELVES] = {
        SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_LIKED) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM) |
            SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER),
        SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER),
        SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM), SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST)};
    char inner[8192], sql[9400], fam[600], has[1800];
    sqlite3_stmt* st = NULL;
    uint32_t n = 0;
    int rc;

    if (shelf >= SEL_HOME_SHELVES || !build_sql(mask[shelf], 2, inner, sizeof inner)) return SQLITE_MISUSE;
    /* The chip keeps an item with a song of the family; Quick access is not filtered (design doc section 11: the chips filter the shelves). */
    sel_home_chip_sql(shelf == SEL_HOME_QUICK ? SEL_HOME_CHIP_ALL : chip, "s.format", fam, sizeof fam);
    if (shelf == SEL_HOME_QUICK || chip == SEL_HOME_CHIP_ALL) {
        snprintf(has, sizeof has, "1");
    } else if (snprintf(has, sizeof has,
             "(CASE k WHEN 4 THEN EXISTS(SELECT 1 FROM songs s WHERE s.album IS nm AND s.artist IS NULLIF(sub,'') AND %s)"
             " WHEN 6 THEN EXISTS(SELECT 1 FROM song_composers c JOIN songs s ON s.key=c.song_key WHERE c.canon=ik AND %s)"
             " WHEN 3 THEN EXISTS(SELECT 1 FROM playlist_entries e JOIN songs s ON s.key=e.key WHERE e.playlist_id=CAST(ik AS INTEGER) AND %s)"
             " ELSE 1 END)",
             fam, fam, fam) >= (int)sizeof has) {
        return SQLITE_TOOBIG;
    }
    if (shelf == SEL_HOME_RECENT) {
        /* Johan 2026-10-29: a stream or Modland play (a history key with no songs row, not a vanished library file) is a single-song card
         * in this shelf, ordered by its last play together with the items. Its format is the one stored with the play (history.format), so it files under the Modules, Chiptunes or Music chip. */
        char nofam[600];
        sel_home_chip_sql(chip, "h.format", nofam, sizeof nofam);
        rc = snprintf(sql, sizeof sql,
                 "WITH " HOME_T " AS (%s) SELECT k,ik,nm,sub FROM ("
                 "SELECT k,ik,nm,sub," HOME_FIN_LAST " AS lpx,sn,tie FROM t WHERE k IN (3,4,6) AND " HOME_FIN ">0 AND %s"
                 " UNION ALL SELECT %u,h.key,h.key,'',MAX(h.played_at),h.key,h.key FROM history h"
                 " WHERE NOT EXISTS(SELECT 1 FROM songs s WHERE s.key=h.key) AND substr(h.key,1,6)<>'local:' AND %s GROUP BY h.key)"
                 " ORDER BY lpx DESC, sn COLLATE NOCASE, tie LIMIT ?1",
                 inner, has, (unsigned)SEL_HOME_ITEM_SONG, nofam);
        if (rc >= (int)sizeof sql) return SQLITE_TOOBIG;
    } else {
        char tl[3000];
        if (snprintf(tl, sizeof tl, tail[shelf], has) >= (int)sizeof tl) return SQLITE_TOOBIG;
        if (snprintf(sql, sizeof sql, "WITH " HOME_T " AS (%s) SELECT k,ik,nm,sub FROM t%s", inner, tl) >= (int)sizeof sql) return SQLITE_TOOBIG;
    }
    rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int64(st, 1, limit);
    while (sqlite3_step(st) == SQLITE_ROW) {
        fn(ctx, (uint32_t)sqlite3_column_int(st, 0), text(st, 1), text(st, 2), text(st, 3));
        n++;
    }
    sqlite3_finalize(st);
    return (int)n;
}
