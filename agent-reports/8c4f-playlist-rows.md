# PSID-PLAY-8C4F (3): playlist page shows one row, 2026-12-05

Status: NOT REPRODUCED on current main binary (build/sdl Selecta.app, built 2026-12-05 00:51). No code change, no branch, no worktree.
Design doc sections: 7/8 collection page (COLLECTION_OPEN), 11.6/11.7.

## Repro (copy of ~/.config/selecta/library.db, deleted afterwards, 1.1 GB)
Exact sidebar path Johan used: chip 0 (Playlists) -> wheel the sidebar list -> click "The 100 Most Remembered C64 Game Tunes".
- 1280x800 canvas: `--input` = `click 59 320` (Playlists chip), `move 100 600`, `wheel 0 -43` (one wheel unit = 96 px), `click 100 594`.
  Result: `plpage id=3 ... songs=99 rows=13` (13 = all that fit in 800 px), `real_rows=13`, rows start comic bakery, 1942, ace ii ...
- 1280x4096 canvas, same path (click 100 2696): `songs=99 rows=99`.
- Then dclick on row 52 (the master of magic): toast "That song cannot be played (modland:pub/modules/PlaySID/...)" and the page
  still reads `songs=99 rows=99`. A failed open drops no rows.
So the library query, engine page and desktop load/draw all keep 99 rows. Dead-key rows are not hidden.

## Where the one row could come from (unverified)
- Johan ran an older build than this binary (check his app's build time vs 00:51 today).
- A non-List view style kept across opens (pls_open keeps the view style, desktop_ui.c:6630 comment I1388L-VIEW): Cover Flow shows ONE
  big cover, the current/playing song. prefs.conf has ui.collection_view = 0 (List), so only if switched in that session.
- He looked at the queue/Now Playing (one song queued from the failed play), as the previous report suspected.
Next step: ask Johan for the platform build time and which view-style button was lit, or a shot of the page.

## Tooling findings (for the next agent)
- Sidebar dump prints at most 64 `sidelib_row` lines (desktop_ui.c:12259), so rows past 63 have no coordinates; compute y = row0_y + 48*k.
- Sorted index of playlist 3 in the Playlists filter is 86 (Streams is not listed).
- `--canvas` max is 4096x4096.
