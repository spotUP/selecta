# PSID-PLAY-8C4F (2): "100 Most Remembered C64 Game Tunes" playlist, 2026-12-05

Status: CAUSE FOUND for the play failure, NOT FIXED. Row-loss cause NOT found. Budget (~40 tool calls) spent. No branch or worktree made.
Design doc sections in play: 7/8 collection page (COLLECTION_OPEN, I678f/I994d3a), 11.7 COLLECTION_VIEW; engine open path.

## Data (copy of ~/.config/selecta/library.db, deleted afterwards)
- playlists.id=3 "The 100 Most Remembered C64 Game Tunes" holds 99 playlist_entries, all keys of the form
  `modland:pub/modules/PlaySID/<Composer>/<title>.psid` (pos 52 = Rob Hubbard/the master of magic.psid).
- 0 of the 99 keys match a songs row: the modland index (516k songs) has NO pub/modules/PlaySID directory.
- https://ftp.modland.com/pub/modules/PlaySID/ and .../Rob Hubbard/the master of magic.psid both return HTTP 404 (checked 2026-12-05).
- The same tunes exist as HVSC rows, e.g. hvsc:MUSICIANS/H/Hubbard_Rob/Master_of_Magic.sid.

## Bug 2 (toast on play): cause
The entry key resolves to a modland URL that no longer exists (modland dropped/moved its PlaySID folder), so the fetch fails and
the engine raises open_failed -> src/uimodel/failtext.c:39 "That song cannot be played (<detail>)". Not a sid replayer bug
(earlier report agent-reports/8c4f-psid-play.md proves PSID plays). Every row of this playlist will fail the same way.
Fix direction (not coded): when a playlist is imported (or at read time), map dead `modland:pub/modules/PlaySID/<Composer>/<title>.psid`
keys to the HVSC row (composer "First Last" -> MUSICIANS/<L>/<Last_First>/, title -> Title_Case_With_Underscores.sid; match
case-insensitively on songs.path WHERE source='hvsc'), as rekey_url_entries (src/library/db/schema.c:470) does for URL keys.
Needs: where the playlist came from (hippoplayer.se import? grep the importer) and a decision whether to rekey in a migration or
resolve at play time. Name matching is fuzzy (e.g. "ace ii", "bomb jack ii"), so expect a miss list.

## Bug 1 (only 1 row shown): NOT found
- Library query (src/library/db/items.c:501-505, LEFT JOIN) returns 99 rows on the db copy.
- Engine coll_build_run/coll_song_row/coll_order_make (src/engine/engine.c ~9123, 9722, 9965) drop nothing; filters reset on open.
- Desktop page load (plugins/ui/desktop/desktop_ui.c ~6387-6555) copies pg->songs / pg->order without filtering.
- Headless GUI repro failed: on the real library the sidebar playlist row sits below the 800 px canvas (y=864) and `wheel` over the
  sidebar did not scroll it; `--exec COLLECTION_OPEN 3 "3"` builds the page (collection_orders=1) but the desktop UI does not show it.
- Suspicion: Johan saw the Now Playing/queue context (one failed song), not the playlist page, or the 1-row view is a UI path
  not traced above. Next: scripted click via the sidebar "Playlists" filter, then read the `plpage ... songs= rows=` dump line.

## Not done
No code, no tests. Toast copyability out of scope (not looked at).
