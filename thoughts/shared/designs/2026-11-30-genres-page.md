---
date: 2026-11-30
author: spot (design agent, session 8c4f)
row: I1392
status: design, awaiting Johan's answers on the open decisions (section 5)
extends: thoughts/shared/plans/2026-10-22-architecture-design.md section 9.2 "Catalogue and library model"; thoughts/shared/plans/2026-10-25-m3-library.md I181 / T85 (genre lookup, `genre:` key)
---

# Genres page and genre filter (I1392)

Johan, ledger row I1392: "Genres are not shown anywhere as a filter." GO given 2026-11-30: a Genres page and a genre filter, the Mac desktop UI first, then the text UI and MUI twins.

This design extends section 9.2 of the architecture design. 9.2 already names genre as a browse dimension ("genre from DEViLBOX `GET /api/genre/:key`") and names `genre:` as a query key. I181/T85 built the lookup, the cache and the `genre:` key. What is missing is (a) a path that fills `songs.genre` from the app, and (b) any browse surface.

Sources for every statement below: code and test fixtures only. The live library.db was not opened. Every count that would come from it is marked "needs Johan OK for a db copy".

## 1. Where genres come from

### 1.1 Today

| Piece | Where | State |
|---|---|---|
| Column `songs.genre TEXT` | `src/library/db/schema.c` | Exists. No index on it. |
| Cache `genre_cache(key, genre, fetched)` | `schema.c` | Exists. Keyed by the UADE key. |
| Lookup and apply | `src/library/db/genre.c`, `sel_library_genre_sync` (line 333) | Works. Caller half reads the file, computes the UADE key (xxh32 of the first 256 KB plus `size & 0xFFFF`), checks `genre_cache`, else calls `GET <devilbox>/api/genre/<ukey>?name=&size=`. Accepts a genre only when JSON `source == "modarchive"`. A 503 or a transport error leaves the song unknown and uncached. `SEL_GENRE_APPLY` writes `songs.genre` unless the user edited the genre (sticker `tag.genre`). |
| Song set | `genre.c:25` `WHERE source = 'local'` | Local songs only, because the key needs the file bytes. |
| Callers | `apps/selecta-cli/library.c:1386` (`library genre --db`) | **Only the CLI.** The app never runs the sync. |
| User edit | `src/library/db/user.c` tag_edit fields `artist, name, album, genre` | Works; stored as sticker `tag.genre`, wins over lookups. |
| Consumers | `user.c:763` "More Like <artist>" shelf; `user.c:1037/1049` info panel Genre line; `similar.c`; `radio.c`; `query.c:34` `genre` key | All read `songs.genre`; all see nothing when it is empty. |
| Source tag `SEL_SRC_GENRE` (0x7008) | `include/selecta/tags.def:489` | Defined. **No source emits it, no sync consumes it.** |
| Sticker `genre` | `src/library/sources/hippo_sync.c`, `plugins/shared/source/uhc_sync.c` | Written as a sticker. Nothing maps it into `songs.genre`. |
| DeepSID "Genre tags" | `src/library/db/deepsid_info.c:59` | Shown in the DeepSID tag group (sticker `deepsid.tags`). Not mapped to `songs.genre`. |

Root cause of I1392, in two parts:

1. No browse surface exists: no item kind, no sidebar chip, no filter chip.
2. Even with a surface, it would be close to empty. Only a CLI command fills `songs.genre`, only for local files, and only when The Mod Archive knows the module. How empty the real library is: **needs Johan OK for a db copy** (one `SELECT COUNT(*) ... WHERE genre<>''` per source). The design does not depend on that number. Part 1 is needed in any case, and part 2 is fixed by rows I1392a/b/k/l.

Johan's note in the row says "we added a custom genre amiga for all tracker etc formats". Nothing in `src/` or `plugins/` writes such a genre (searched: `genre` in `src/library`, `plugins/`, `src/engine`). **Unverified.** It may live on the DEViLBOX server side. Decision D2 in section 5 covers it.

### 1.2 What each source could supply

| Source | Genre available | How | Row |
|---|---|---|---|
| Local files (modules) | The Mod Archive genre through DEViLBOX | Existing `sel_library_genre_sync`, run by the app as a background job | I1392b |
| Local files (MP3, FLAC, Ogg) | ID3 TCON / Vorbis GENRE | No tag reader for it today. Out of scope for I1392; new row if Johan wants it (D4). | - |
| Modland | Directory gives format only, no genre | Same DEViLBOX lookup once a song's bytes are cached (after first play or prefetch); key = UADE key of the cached file. Optional format-family fallback (D2). | I1392b |
| hippoplayer.se / UHC | Sticker `genre` already written | Map it into `songs.genre` through `SEL_SRC_GENRE` in the sync row fill | I1392a |
| HVSC | No STIL genre | DeepSID "Genre tags" group (sticker `deepsid.tags`), first genre tag wins | I1392l |
| DLNA | `upnp:genre` in DIDL-Lite | Parse it in `plugins/sources/dlna` next to the artist parse (`dlna_artist.h`), emit `SEL_SRC_GENRE` | I1392k |
| Streams (Radio Browser, Jamendo) | Radio Browser `tags`, Jamendo `genre` | Emit `SEL_SRC_GENRE` per station or track. Stations show in the Genres page only if D3 says so. | later row |

Precedence when several supply one song (highest first): user edit (`tag.genre`) > source tag (`SEL_SRC_GENRE`) > DEViLBOX lookup > format-family fallback. `SEL_GENRE_APPLY` already enforces the first rule; I1392a adds the second (a lookup never overwrites a source value).

## 2. Mac desktop UI

Reference look: Spotify "Browse all" for the page, Spotify filter chips for the filter. Full English labels, lucide-style flat icons through the existing icon set, no emojis, design tokens only.

### 2.1 Sidebar entry and Genres page

- New sidebar filter chip **"Genres"**, appended last after "Formats" in the shared chip tables, so every older chip index keeps its meaning (the I1394 rule).
- Clicking the chip shows genre rows in the sidebar library list, exactly as "Formats" shows format rows: label = genre name, subtitle = song count ("312 songs"), sort = count descending then name (same `printf('%010d', 1000000000-n)` sort key as PART_FORMAT).
- Clicking a genre row opens the collection page for that genre (page label "Genre", title = genre name). The page is the existing collection song list: same columns, play all, shuffle, sort, the tag filter chip, the grid/list toggle. No new page type.
- Header art: the existing collection header with the majority-format stamp (`stamp_sql` branch, same as Formats). No new artwork pipeline.
- Empty state (no song has a genre yet): the chip still shows, with the line "No genres yet. Selecta looks them up in the background as songs are scanned and played." This needs I1392b, else the line is a lie.

**Reused pattern: I1394 Formats** (commit e94b9cec, report `agent-reports/I1394-formats.md`): item kind + `PART_*` union part + `collection_sql` branch + chip appended in `browse.c` / `libfilter.c` + route kind + page label. Genres is a clone of it with `songs.genre` instead of `songs.format`.

### 2.2 Genre filter chip on song lists

- On every collection song list (album, artist, playlist, source, format, liked, recent), a chip **"Genre: All"** next to the existing tag chip. Click cycles or opens a small menu of the genres present in that list, with counts ("Ambient 12"). Selecting one filters the list; "All" clears it.
- Shown only when the list has at least one song with a genre, same rule as the tag chip.
- The genre page itself hides the genre chip (it would be a no-op).

**Reused pattern: I1440n2/n3 collection tag filter**: command `COLLECTION_TAG` and `e->coll_tag` in the engine, `sel_coll_order_build(..., tag, out)` in `src/engine/collorder.c`, uimodel helpers `sel_uim_tag_name/count/tagchip_label/tag_next/tag_line` in `include/selecta/uimodel/pages.h`, drawn in `desktop_ui.c` (around lines 3542-3548, 6505, 7651) and `mui_ui.c` (around 3301, 3810, 5770). The genre filter is a second instance of that pattern, with a genre field per row instead of tags.

### 2.3 Source browse facet (optional, D5)

Source pages (Modland, HVSC, hippoplayer.se) have drill facets in `src/uimodel/drill.c` `k_facets` (years, groups, albums, letters, chips; I1521c). A "Genres" facet appended there would give "Modland > Genres > Chiptune". Same SQL as 3.1 with a source restriction. Optional, because the sidebar page already covers it.

## 3. Library API, text UI, MUI

### 3.1 Library (single source of truth: `src/library`)

All genre SQL lives in `src/library/db/items.c` and `schema.c`. No UI builds SQL or groups genres itself.

- **Schema V33** (`schema.c`; V32 is the latest, empty): index for the group-by and the per-genre list.
  `CREATE INDEX IF NOT EXISTS songs_genre ON songs(genre COLLATE NOCASE, source, artist) WHERE genre<>''`
  Partial index, same style as V28 `songs_source_year ... WHERE year>0`. Old Amiga databases migrate through the normal path.
- **Item kind** `SEL_LIB_ITEM_GENRE = 10` in `include/selecta/library_item.h`, inserted before the RADIO mask bit; `SEL_LIB_ITEM_KINDS` becomes 11. Check every `SEL_LIB_ITEM_ALL` / `EVERY` user while doing it (I1394 hit the same question: ALL is `(1<<FORMAT)-1`, so whether GENRE joins ALL is a choice; it should not, same as FORMAT, so mixed lists do not fill with genre rows).
- **Union part** `PART_GENRE`, a clone of `PART_FORMAT`:
  `SELECT 10, g.genre, g.genre, '', g.n, 0,0,0,0, printf('%010d',1000000000-g.n), 0, IFNULL((SELECT at FROM opened WHERE kind=10 AND id=g.genre),0) FROM (SELECT genre, COUNT(*) AS n FROM songs WHERE source IN (SELECT source FROM source_songs) AND IFNULL(genre,'')<>'' GROUP BY genre COLLATE NOCASE) g`
  The `source_songs` restriction keeps the count equal to what the genre page lists (I1394 risk: format counts include rows the page then hides).
- **Collection SQL** branch: `SONG_COLS WHERE s.source IN (SELECT source FROM source_songs) AND s.genre=?1 COLLATE NOCASE ORDER BY s.id`; `format_sql` / `stamp_sql` branches for the header stamp.
- **Genre on collection rows**: `sel_coll_rec` gains a `genre` field (filled from `SONG_COLS`, which needs `s.genre` added if not present), so the engine filter needs no extra query.
- **Writing genres** (I1392a/b): sync fills map `SEL_SRC_GENRE` into the row; the scan upsert (`scan.c:14`) gains the genre column with the rule "set when empty or when the old value came from a lookup". The background job (`src/library/db/job.c`, a new slot next to prefetch/rating/vote/lyric) runs `sel_library_genre_sync` after a scan and for archive songs whose bytes are cached. It runs off the screen thread (rule 1a), batches its HTTP calls at the existing pacing, and on the Amiga runs inline in the job slot at low rate (job.c already does this for its other slots).

### 3.2 Engine

- Command `COLLECTION_GENRE` with argument `s` in `commands.def` next to `COLLECTION_TAG` (line 120); state `e->coll_genre`; cleared on page change, like `coll_tag`.
- `sel_coll_order_build` gains a `genre` argument; a row passes when `genre` is empty or equals the row genre (case-insensitive). Tag and genre filters combine with AND.
- Route kind name `"genre"` in `route.c`; page label `"Genre"`. The engine opens a genre item through the generic collection path, as for formats.

### 3.3 Shared uimodel (one model for all three UIs)

- `src/uimodel/browse.c` `g_side_chip_name/mask`: append `"Genres"`, `SEL_UIM_SIDE_CHIPS` 8 to 9.
- `src/uimodel/libfilter.c` `k_lfilter_label/mask`: append `"Genres"`, `SEL_UIM_LFILTERS` 9 to 10.
- `include/selecta/uimodel/pages.h`: `sel_uim_genre_count`, `sel_uim_genre_name`, `sel_uim_genrechip_label` ("Genre: All" / "Genre: Ambient"), `sel_uim_genre_next`, `sel_uim_genre_line`, max `SEL_UIM_GENRE_MAX 32`. Same shape as the tag helpers; implementation next to them.

### 3.4 Text UI twin

- The library filter list loops over `SEL_UIM_LFILTERS`, so the "Genres" filter appears without text UI code (I1394 showed this).
- The collection page gets the genre chip line from `sel_uim_genre_line`, drawn where the tag chip line is drawn, with the same key binding pattern as the tag chip (next key cycles). Plain ASCII only.

### 3.5 MUI 3.8 twin (1:1 with Mac)

- Sidebar: `MUI_SIDE_ROW` follows `SEL_UIM_SIDE_CHIPS`, so the Genres chip appears; the genre rows use the existing library list (same as Formats).
- Genre page: the existing MUI collection page (grid or list, `2026-11-27-mui-collection-grid.md`).
- Genre filter: a Cycle gadget fed by `sel_uim_genre_name`, placed beside the tag Cycle at the `mui_ui.c` tag chip sites. MUI 3.8 classes only (Cycle, List), no MUI 4/5.
- Amiga (rule 4a): no exemption needed. SQL runs in the library worker; the index keeps the group-by cheap on 68k. Rig check in I1392m.

## 4. Implementation rows

Each row is one branch, one owner, one test. Builds go through buildq, one combined build per app.

| Row | Work | Test (ctest) |
|---|---|---|
| I1392a | Sync fills map `SEL_SRC_GENRE` and the hippo/UHC `genre` sticker into `songs.genre`; scan upsert gains genre with the precedence rule (section 1.2) | new `library-genre-source`: fixture source with SRC_GENRE, assert `songs.genre`, assert a later lookup does not overwrite it, assert a user edit wins |
| I1392b | Background genre job slot in `job.c`: after scan and for cached archive songs; off the screen thread | extend T85 `devilbox-genre-songdb` (`tests/net/devilbox_genre.cmake`): app-path job run against the fixtures, second run 0 requests |
| I1392c | Schema V33 partial index `songs_genre` | `library-schema` migration test: V32 db migrates, index exists, `EXPLAIN QUERY PLAN` of the group-by uses it |
| I1392d | `SEL_LIB_ITEM_GENRE`, `PART_GENRE`, collection/format/stamp SQL, route kind `genre` | `library-items`: fixture with 3 genres, counts and sort order, genre collection lists the right songs |
| I1392e | uimodel chips (browse.c, libfilter.c) | `libfilter` test (filter count 10, label "Genres"); `mui-contract` filter count |
| I1392f | Desktop Genres chip, genre rows, genre page label, empty-state line | new `dui-sidebar-genres` (clone of `tests/dui/sidebar_formats.cmake`, fixture sql with genres) |
| I1392g | Engine `COLLECTION_GENRE`, `e->coll_genre`, `sel_coll_rec.genre`, `sel_coll_order_build` genre argument | `coll-order` test: genre filter, genre AND tag |
| I1392h | uimodel `sel_uim_genre_*` helpers plus desktop genre chip on collection pages | `uimodel-pages` unit cases; new `dui-collection-genre` (chip shows, filters, hides on genre page) |
| I1392i | Text UI genre chip line | text UI screen-dump test for the collection page with a genre filter |
| I1392j | MUI Genres chip, genre page, genre Cycle | `mui-contract` (chip count, Cycle present); rig check in I1392m |
| I1392k | DLNA `upnp:genre` parse, emit `SEL_SRC_GENRE` | DLNA plugin fixture test with a DIDL item carrying `upnp:genre` |
| I1392l | DeepSID genre tags into `songs.genre` (first genre tag) | `deepsid-info` fixture test: song with a genre tag gets `songs.genre` |
| I1392m | Amiga combined build and rig check: Genres chip, genre page, genre Cycle, on one rig turn with a real song | rig check per `rig-test-at-end`; agent sees it work before staging |
| I1392n | Johan's Mac PASS: sidebar Genres, open a genre, filter an album by genre | human check |
| I1392o | D2 format-family fallback genre (Amiga / C64 / Chip), stored as derived so any real genre wins | `library-genre-source`: song with no lookup gets the family genre; a later real genre replaces it |
| I1392p | D3 stations on the Genres page under their tag; genre rows handle the station row kind | `library-items`: genre collection lists songs and stations; `dui-sidebar-genres` fixture has one station |
| I1392q | D4 local MP3/FLAC ID3 TCON / Vorbis GENRE into `songs.genre` at scan | scan fixture test: tagged MP3 and FLAC get their genre |
| I1392r | D5 source drill facet "Genres" on source pages (section 2.3) | `dui-source-drill-enter` style test: facet shows and filters |

Order: a, b, c, d first (data and query; no UI before data exists), then e, f (Mac page), g, h (Mac filter), then i, j (twins, in lockstep), k, l (more sources), m, n. Rows o and q go with a (data); p with d; r after f. Rows k and l are independent of the UI rows and can run in parallel with them.

## 5. Decisions (Johan 2026-11-30)

- **D1 Chip place**: "Genres" appended last, after "Formats". Chip indexes stay stable.
- **D2 Format-family fallback**: YES. A song with no looked-up genre gets "Amiga" (tracker and Amiga formats), "C64" (SID) or "Chip" (other chip formats). Mark it as derived so a real genre always wins.
- **D3 Streams**: INCLUDED. Radio stations appear on the Genres page under their tag; the page mixes songs and stations, so the row code must handle the station row kind.
- **D4 ID3/Vorbis genre for local MP3/FLAC**: INSIDE I1392 (now).
- **D5 Source drill facet "Genres"**: INSIDE I1392 (now).

## 6. Risks

- Genre names vary in case and spelling ("Chiptune", "chiptune", "Chip"). Grouping is `COLLATE NOCASE`; spelling merges are a later normalisation table, not part of I1392.
- DEViLBOX genre covers only modules The Mod Archive knows. Coverage on the real library: needs Johan OK for a db copy.
- Background lookups make network calls per song. They reuse the existing cache and pacing; 503 leaves songs uncached so they retry later, and the job must back off on repeated 503s so it does not hammer the server.
