# I1522-YTNAME5: source keys no longer show as a second line; engine snapshot title test

Branch worktree-agent-a2ed2eb7cb965bd0f, fast-forwarded to main 2aabc2ec first (the worktree started on an older base). Not built.

## Finding (item 1)
The Queue page rows (desktop_ui.c near 5462) draw ONE line (queue_title_show); no raw key second line exists there on main. The second line is on the TV Queue scene, the Up Next card and the TV by-line card: artist (tv_artist_of) else queue_format (file extension label). That fallback was wrong for source keys.

## Change
- plugins/ui/desktop/desktop_ui.c tv_artist_of: for a ref not starting with "/" and no artist, falls back to SEL_SONG_TEXT_GROUP (album else source name, existing engine text), else empty; returns 1 so the callers skip the format fallback. A pending read sets qt_pending so desk_queue_text_follow repaints. File paths unchanged (return 0 on miss).
- tests/engine/catalogue_length_render_test.c: new block, relative key rel.sdb (stand-in for youtube:id) with a catalogue name and a fake replayer that sets no title tag; asserts song.meta title equals the catalogue title (refresh_snapshot path).
- tests/dui/queue_ytname.cmake: after removing the qpath debug rows, the Queue page dump must not contain youtube:aaaaaaaaaaa.

## Checks
cc -fsyntax-only (build/sdl flags): desktop_ui.c rc=0, catalogue_length_render_test.c rc=0.

## Unverified
- Neither test run. The engine test assumes QUEUE_ADD of a relative key opens relative to cwd and the snapshot gets the catalogue title after pump_reads; if the engine absolutises the path, the test needs a different key shape.
- The dui assertion assumes no other dump line carries the raw key.
- The TV second-line change is not visually checked.
