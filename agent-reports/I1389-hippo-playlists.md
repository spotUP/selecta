# I1389: HippoPlayer playlists open as playlists

Johan, 2026-11-14: "hippoplayer playlists can't be played yet, no player for .prg" and "they dont list their songs they just list
the playlist name".

## Root cause

Violated invariant: a key of a `SEL_SOURCE_PLAYLISTS_ONLY` source (`hippo:<file>.prg`) names a playlist, never a song, so it must
never reach `begin_song` or the replayer lookup.

Root-cause layer: the engine song-open and queue-insert paths (`cmd_OPEN`, `queue_insert` in src/engine/engine.c), which every UI
(Mac, text, MUI) goes through. The hippo sync writes one catalogue song row per list (source `hippo`, path = the .prg filename,
name = the list title). Search results, home rows and source lists show that row; activating it sent `hippo:<file>.prg` to
`begin_song`, which found no replayer for `.prg`. The Playlists-group path (folder playlist rows, `PLAYLIST_PLAY`,
`COLLECTION_OPEN` kind playlist; I1058/I1266) was already correct.

## Fix

- `src/library/sources/hippo_net.c`: `sel_hippo_playlist_of_key(lib, key)` maps `hippo:<file>` to the HippoPlayer playlist id:
  it reads the list file -> title records with `sel_hippo_each_file` (refetching the index when the lists are missing, same
  helper `each_file_refetch` the lazy open now uses), then looks the title up under the HippoPlayer folder.
- `src/library/sources/hippo_sync.c`: `sel_hippo_playlist_named` (title -> playlist id under the HippoPlayer folder); the folder
  lookup is extracted to `tree_folder` and shared with `ensure_folder`.
- `src/engine/engine.c`: `playlist_key_play` catches any key whose source has `SEL_SOURCE_PLAYLISTS_ONLY` in `cmd_OPEN` and
  `queue_insert`. It posts the existing playlist-play worker op with the key; the worker resolves the id, runs the existing lazy
  fill (`sel_hippo_ensure_playlist`, the one prg parser) and reads the song keys; the done callback queues them. OPEN,
  VIEW_ACTIVATE and PLAY_QUERY start the first song; QUEUE_ADD, QUEUE_PLAY_NEXT, QUEUE_ADD_QUERY and RADIO only queue. No
  playlist or no songs: `not_found` error, nothing queued.
- Known limit (code comment): the songs are appended at the queue end, not at the insert position (matters only for play-next).

## Tests

All PASS, build/host Debug at 7a21bc93 (`nice -n 19 ctest -R hippo -j2`, then the queue/playlist set):

- New test `hippo-lazy-open-row` PASS. OPEN `hippo:LMan_SID_Chip_Club.prg` queued 2 songs,
  `hvsc:MUSICIANS/L/LMan/Acid.sid` and `http://example.invalid/a.mod`, after one prg fetch. The first song started; its
  `open_failed` is expected because the fixture has no HVSC file. QUEUE_ADD of the same row queued the 2 songs again with no
  new fetch. No queue entry is a hippo key or a .prg.
- `source-hippo`, `hippo-not-a-source`, `source-hippo-net`, `hippo-lazy-open`, `hippo-lazy-open-index-cleared`,
  `hippo-lazy-open-page`, `hippo-publish`, `dui-hippo-lists-resync`: PASS.
- `queue-engine`, `queue-history`, `queue-scope-album`, `queue-random-order`, `playlist-verbs`, `playlist-create`: PASS.
- Amiga 68020 cross build of `selecta_library` and `selecta_core` (holds engine.c): PASS, no warnings.

## Unverified

- No live UI check on Mac, text UI or MUI. All three send OPEN / VIEW_ACTIVATE / QUEUE_ADD with the row key into the engine path
  above (shared engine code), so they get the fix by construction; not seen on screen.
- Not checked against the live hippoplayer.se server, only the net fixture.
- No rig run (brief: none).

## Commits

- 7a21bc93 Open HippoPlayer source rows as playlists, never as songs (I1389)
- this report
