---
date: 2026-11-25
topic: Merge an online library row with its saved-file row (file wins, link kept)
tags: [youtube, yt-dlp, library, merge, stickers, i285n, i285p, i285o]
status: final
row: I285n2
extends:
  - agent-reports/I285n-save-file.md, "Open question" (online pinned row vs saved file row) and "Known limits" (toast before save ends)
  - thoughts/shared/designs/2026-11-24-i285p-ytdlp-sites.md, section 2.1 (per-site source keys <site>:<path>) and 3.2 (save and pin for the sites)
  - thoughts/shared/designs/2026-11-24-i285o-chapters-thumbs-lyrics.md, section 3 (thumbnail under the dz id of the meta key, "Cover follows the song when I285n saves it") and section 5 (extras hook reads the spool info.json)
---

# I285n2: one row per saved online song

Johan 2026-11-24: "Merge, file wins". When the user saves an online song to the
library, the library keeps one row. That row plays the local file and keeps the
online link as a metadata field.

This design extends the I285n save step (`cmd_SOURCE_SAVE`, `wq_save_run`,
`wq_save_done` in `src/engine/engine.c`, about lines 6350-6400), which today
writes `<dir>/<id>.<ext>` and rescans `<dir>`. The rescan adds a new row
`local:<dir>/<id>.<ext>`. The pinned row `youtube:<id>` stays, so the user sees
two rows. This design removes the pinned row and keeps its user data.

## 1. Where the link lives

Searched: `songs` columns (`src/library/db/schema.c`), `stickers`, `cues`,
`song_meta_key`. No link, origin or URL column exists. The per-song metadata
store is `stickers(key, name, value)` (already holds `stil.*`, `tag.*`,
`lengths_ms`).

Recommended: sticker `origin` on the file key. The value is the online song
key, not a URL: `youtube:<11-char id>`, `soundcloud:<path>`,
`bandcamp:<path>`, `mixcloud:<path>`, `vimeo:<path>` (I285p 2.1).

- The public URL is derived on demand with `source->url(path)`
  (`include/selecta/source.h:85-117`). The db never stores a URL that can go
  stale.
- Fallback playback (section 6) opens the origin key directly.
- No `ALTER TABLE`, so no 721 ms per-column cost on a 68020.

Schema v28 adds one partial index for the reverse lookup (online key to file
key):

```sql
CREATE INDEX IF NOT EXISTS stickers_origin ON stickers(value) WHERE name='origin';
```

Mirror it in `SCHEMA_FINAL`; ctest `library-schema-final` checks the mirror.
Alpha db: no migration backup (memory "No backup of alpha db").

## 2. Match key

The match is exact. There is no fuzzy title or md5 match.

- Online key: the `SOURCE_SAVE` argument (`youtube:<id>` or an I285p site key).
- File key: `local:<final path>`, the path `wq_save_run` renames the `.part`
  file to.

`wq_save_run` writes sticker `origin = <online key>` on the file key right
after a successful rename. A sticker needs no `songs` row, so it is safe
before the scan has added the file. The sticker is the persistent record of
the link. A crash or a queued scan (`scan_request` defers to `scan_next`)
loses nothing.

After every scan completes, the engine submits one merge op (section 3). The
op is idempotent: it merges every local row that has an `origin` sticker and
whose origin key still has a `songs` row. So a merge that missed its scan
(app quit, scan queued) heals on the next scan.

The online row is deleted only after the file row exists. A failed save writes
no sticker, so nothing merges (existing test `youtube-save` already asserts a
failed save leaves nothing).

## 3. Merge op: what moves

New library request `SEL_LIB_REQ_MERGE_ORIGIN` with function
`sel_library_merge_origin` in `src/library/db/scan.c`, next to
`sel_library_move`. It reuses `KEYED_TABLES[]` from scan.c as the single list
of keyed tables. It does not copy the list.

`sel_library_move` uses `UPDATE OR REPLACE` (destination overwritten). The
merge needs "file wins", so it uses the opposite pair per table:

```sql
UPDATE OR IGNORE <t> SET key=?file WHERE key=?origin;  -- move what the file does not have
DELETE FROM <t> WHERE key=?origin;                     -- drop the online leftovers
```

Per table:

| Data | Result after merge |
| --- | --- |
| history (play counts) | All rows move (history has its own id key, nothing conflicts). Play count = file plays + online plays. |
| ratings, notes, flags, kept, liked | File value kept if set, else the online value moves. |
| cues | Online cues move only if the file has none (cue idx collide). |
| playlist_entries | Entries move; the playlist position stays. |
| stickers | File stickers win. The online `lengths_ms` sticker is dropped (the file scan measures its own length). |
| song_composers, song_strings, item_formats, opened | Re-keyed or dropped the same way. |
| song_meta_key | The cached row of the file key is deleted, so section 4 routes it again. |
| songs, files | Online row deleted (reuse the `song_remove` pattern in `src/library/db/folders.c:211`). |

Then `sel_dup_after` for the file key, as `sel_library_move` does.

Queue entries: the engine queue (`sel_queue`) is in memory and holds key
strings. No queue persistence was found (unverified beyond a grep of
`sel_queue` save paths). On the merge done event the engine rewrites queue
entries equal to the origin key to the file key. The playing song is not
restarted; the next play of it opens the file.

Re-pin guard: `search_pin` (engine.c ~3885) and `cmd_OPEN` of an online key
first look up `stickers_origin`. If a local row owns that origin, the engine
opens the local file and pins nothing. Without this guard, playing the same
YouTube search hit again would add the online row back. Callers of
`search_pin`: cmd_OPEN (~4151), queue_insert (~5041), ~8295, ~12320, ~12325.
The guard goes inside `search_pin` once, not at each caller.

## 4. Cover art

`dz_step` in `src/library/db/art_scrape.c:605-624` resolves the meta key first
(`SEL_ART_META_KEY`), then calls `yt_thumb` when the meta key starts with
`youtube:`. The thumbnail lives under `sel_art_dz_id(meta key)` (I285o 3).

New meta route `SEL_META_ORIGIN` in `sel_meta_key` (`src/library/db/user.c`
~318; enum in `db_internal.h:217`). It runs after SID and before HASH: a song
with an `origin` sticker gets the origin key as its meta key. The file row
then shows the same thumbnail and scraped facts as the online row did, with no
new art fetch. The merge clears the cached `song_meta_key` row of the file key
(section 3).

Embedded art in the saved file (when yt-dlp embeds a thumbnail) still wins
through the normal art order; the route only changes the scrape key.

## 5. Chapters

Today chapters are read live from the spool `<id>.info.json` through
`sel_source_extras(&shost, e->chap_for, ...)` (engine.c ~13205). A local file
key has no extras hook, and the spool file goes away.

Recommended: the save run also writes the info json (`--write-info-json -o
'infojson:<dir>/<name>'`, proven in agent-reports/I285o1-side-files.md),
parses the chapter list with the I285o5 parser, stores it as sticker
`chapters` on the file key (`<start_ms>\t<title>` lines), and deletes the
json. `chapters_poll` falls back to the sticker when the source has no extras.
Alternative (D5): store chapters as `cues` rows.

## 6. Reverse case: file first, link added later

New song-menu action "Add Online Link..." on local rows. It asks for a URL and
sends new command `SOURCE_LINK <file key> <url>` (commands.def, group
`playlists`, label "Add Online Link").

- `sel_song_key_of_url` maps the URL to an online key (YouTube and the I285p
  sites). An unknown URL answers `link_failed` with the reason.
- Sets sticker `origin` on the file key.
- If an online row with that key exists, submits the merge op (section 3).
- Without an online row, only the link and the cover route change.

"Remove Online Link" deletes the `origin` sticker and the cached meta key row.

## 7. File deleted later

The row keeps the `origin` sticker, so the song is not lost.

Recommended: fall back to online. When the open of a local key fails with "file
missing" (`report_open_failed`, engine.c ~3070) and the key has an `origin`
sticker, the engine opens the origin key instead and toasts "File missing,
playing online". A rescan that removes the missing file re-keys the row to the
origin key with `sel_library_move`, so the row becomes the online row again
with all user data.

Options in D4.

## 8. UI twins (full English labels)

| Place | Mac (desktop_ui.c) | Text (text_ui.c) | MUI (mui_ui.c) |
| --- | --- | --- | --- |
| Song Information row | "Online Link" with the https URL; click opens it via `desk_open_url` (same pattern as the CSDb link, desktop_ui.c ~9443) | "Online Link" line with the URL | "Online Link" row; clickable through `sel_uim_si_url` (mui_ui.c ~233) |
| Song menu, local row | "Add Online Link...", "Remove Online Link" | same items in the song menu | same items in the song context menu |
| Song menu, online row | "Save to Library" (exists) | "Save to Library" (missing today, add) | "Save to Library" (answers "Saving needs the Mac or Pi" on Amiga) |
| Toast on merge done | "Saved to Library" (moved from send time to merge done) | status line "Saved to Library" | status bar "Saved to Library" |

The panel row is built once in `SEL_USER_PANEL` (user.c ~1016, `panel_put`)
so all three UIs get it from the shared model. The URL comes from
`source->url(path)` of the origin key. Label choice is D2.

## 9. Amiga impact (RULES 4a)

- Saving is exempt on Amiga: no yt-dlp pipe (I285n answers `save_failed`). The
  Pi relay (I285p D5) can save later; out of scope here.
- Shared code runs on Amiga with no exemption: v28 index, `origin` sticker,
  merge op, `SEL_META_ORIGIN`, panel row, `SOURCE_LINK`, the re-pin guard and
  the file-missing fallback. A library db copied from the Mac shows merged rows
  on Amiga.
- Cost: one partial index (no ALTER), one indexed sticker lookup per meta route
  miss. The merge op runs only after a scan, on the writer thread.
- MUI menu items and panel row are rig-checked once at the end of the batch
  (memory "Rig test at end").

## 10. Tests

| Test (ctest name) | Asserts |
| --- | --- |
| `youtube-save-merge` (extend tests/net/youtube_save.cmake) | After SOURCE_SAVE with a rated, played online row: one row left, key `local:...`; rating and history moved; sticker `origin=youtube:aaaaaaaaaaa`; no `youtube:` songs row |
| `youtube-save-merge-conflict` | File row already rated 5, online rated 2: rating stays 5; play count is the sum |
| `youtube-save-merge-restart` | Sticker written, scan not run (engine quit); next start + scan merges |
| `youtube-repin-local` | After merge, OPEN of the youtube hit opens the local file; no new `youtube:` row |
| `library-origin-link` | SOURCE_LINK on a local row with an existing online row merges; bad URL answers link_failed |
| `library-origin-missing` | Delete the file, OPEN plays the origin key; rescan re-keys the row to `youtube:` with data intact |
| `library-meta-origin` | `sel_meta_key` of a linked file returns the origin key with route ORIGIN |
| `youtube-save-chapters` | Fake yt-dlp info json with 3 chapters: sticker `chapters` has 3 lines; STATUS shows 3 chapters for the file |
| `soundcloud-save-merge` | Same as youtube-save-merge for a `soundcloud:` key (I285p) |
| `library-schema-final` (existing) | v28 index present in both chain and SCHEMA_FINAL |

All hermetic (fake yt-dlp, temp db). Run only these plus `youtube-save`.

## 11. Build rows (sonnet-sized)

1. I285n2a schema v28: `stickers_origin` partial index in `g_migrations` and `SCHEMA_FINAL`; update `library-schema-final`.
2. I285n2b merge op: `SEL_LIB_REQ_MERGE_ORIGIN` / `sel_library_merge_origin` in scan.c over `KEYED_TABLES`, the extra tables of section 3, `sel_dup_after`; test `library-meta-origin` prep fixtures.
3. I285n2c save hook: `wq_save_run` writes the `origin` sticker after rename; scan-done submits the merge op; merge-done rewrites queue keys and sends the toast; tests `youtube-save-merge`, `-conflict`, `-restart`, `soundcloud-save-merge`.
4. I285n2d re-pin guard in `search_pin` and online `cmd_OPEN`; test `youtube-repin-local`.
5. I285n2e meta route `SEL_META_ORIGIN` in `sel_meta_key`; test `library-meta-origin`.
6. I285n2f chapters sticker: save run writes info json, stores `chapters`, `chapters_poll` fallback; test `youtube-save-chapters`.
7. I285n2g `SOURCE_LINK` and unlink commands (commands.def + engine); test `library-origin-link`.
8. I285n2h panel row "Online Link" in `SEL_USER_PANEL`; Mac click, text line, MUI clickable row.
9. I285n2i song-menu items in Mac, text and MUI ("Add Online Link...", "Remove Online Link", text "Save to Library").
10. I285n2j file-missing fallback and rescan re-key; test `library-origin-missing`.
11. I285n2k one rig check on Amiga at the end (MUI row + menu items), then Mac live check.
12. I285n2l one-time backfill (D6a): at library open, once (meta `origin_backfill`, set only after a clean pass), every local row named `<11-char id>.<ext>` whose `youtube:<id>` row exists gets sticker `origin` and merges by the section 3 op (file wins). Match is the exact id plus an existing online row, not the save dir (the db never stored it). Shared code, runs on Amiga (one PK range probe when no `youtube:` row exists). Test `library-origin-backfill`.

Rows 1 and 2 first; 3-7 depend on 2; 8-10 can run in parallel after 5.

## 12. Decisions (recommendation first; all answered by Johan 2026-11-25: (a) for every decision)

- **D1 Where the link lives.** (a) Sticker `origin` holding the online key + partial index (Recommended: no ALTER, reuses the metadata store). (b) New `songs.origin` column (one ALTER, 721 ms on 68020). (c) Store the URL instead of the key (goes stale, needs parsing to play). **Answer 2026-11-25: (a) sticker `origin` + partial index.**
- **D2 Panel label.** (a) "Online Link" for every site (Recommended: one label for YouTube and I285p sites). (b) Site name, e.g. "YouTube Link", "SoundCloud Link". **Answer 2026-11-25: (a) "Online Link" for every site.**
- **D3 Conflict when both rows have a rating or note.** (a) File value wins, online value fills gaps only (Recommended: matches "file wins"). (b) Higher rating wins. (c) Online value wins (it was the one the user rated while listening). **Answer 2026-11-25: (a) file value wins, online fills gaps.**
- **D4 File deleted later.** (a) Fall back to the online key and re-key on rescan (Recommended: no data lost, still plays). (b) Mark the row missing, keep the link, no playback. (c) Delete the row like any missing file. **Answer 2026-11-25: (a) fall back to online key, re-key on rescan.**
- **D5 Chapters storage.** (a) Sticker `chapters` (Recommended: no schema change, same store). (b) `cues` rows (shows in the cue UI, but mixes user cues with site chapters). **Answer 2026-11-25: (a) sticker `chapters`.**
- **D6 Files saved before this ships.** (a) One-time backfill: local files named `<11-char id>.<ext>` in the save dir with a matching `youtube:` row get the `origin` sticker and merge (Recommended: cleans up Johan's current duplicates). (b) No backfill; user links them by hand with "Add Online Link...". **Answer 2026-11-25: (a) one-time backfill.**
- **D7 Queue entries of the playing song.** (a) Rewrite queued keys on merge done, do not restart the playing song (Recommended). (b) Also switch the playing song to the file at once (seek to the same position). **Answer 2026-11-25: (a) rewrite queued keys only.**
