# 8C4F-REGRESS-12 part 3: own-album cover spinner

Commit 8249060fe on local main (not pushed).

## Cause
6569510c1 tagged an album-pass GET with a song only through g_turn_album/g_turn_hash, which dz_step set. The album pass starts at
engine start and fetched the playing song's album before PLAY, untagged; dz_step ran only after that GET, and never with Demozoo off.

## Fix
- src/library/db/art_scrape.c: g_target_album / g_fetching_album (albums.id) next to g_target / g_fetching. scrape_step sets
  g_target_album to the album it works on; scrape_get copies both to the on-the-wire pair and clears them after; scrape_target (song turns)
  clears the album. g_turn_album / g_turn_hash removed. sel_library_cover_fetching(lib, ref, album) matches the album id or the song key hash.
- src/engine/engine.c sel_engine_cover_fetching: passes view_art_id(e, ref), the I906d art id cache (a miss queues the rd_art read on
  the next pump and answers 0 until it lands). No library call on the UI thread, none on the job thread.
- include/selecta/engine.h: sel_engine_cover_fetching takes a non-const engine (it fills the cache). db.h signature updated.
- MUI: same engine call, no source edit.

## Thread safety
- g_target, g_fetching, g_target_album, g_fetching_album: written only by the library job thread, each a separate relaxed __atomic
  store/load; a reader can see the pair one GET apart (at most one frame of wrong spinner).
- Engine art cache (art_cache, art_want*): pump/UI thread only, as for view_art_id; rd_art results are merged on the pump.

## Tests
build/sdl ctest 9/9 PASS: dui-cover-download-spinner, dui-cover-spinner-other-album, dui-cover-slideshow, art-scrape,
dui-nowplaying-panel, mui-descriptor, mui-wait-contract (+ net fixtures). Log: scratchpad/ctest13.log.

## Not done
Amiga build not run (MUI caller passes a non-const engine, so the signature change should compile there; unverified).
