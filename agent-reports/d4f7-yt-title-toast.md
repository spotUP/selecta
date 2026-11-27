# D4F7: YouTube titles show the video id; Now Playing toast flickers

Agent a35a6c84, 2026-11-27. Commit dcd012ab9 on branch worktree-agent-a35a6c8491ea835f4. Code only, not built.

## YTTITLE-D4F7: root cause

- Every list gets its title through `sel_engine_song_text` -> `sel_library_song_title`, which reads `songs.name` for the key. When no row matches, `sel_engine_queue_name` falls back to the key leaf, which for YouTube is the video id.
- Only pins (search hits) create a `songs` row for a YouTube key, through the scan.c upsert. A link played from the queue, history or a pasted URL never gets a row.
- `chapters_poll` reads title, uploader and length from the yt-dlp info JSON and submits META_FILL. SEL_USER_META_FILL only UPDATEs, so with no row it wrote nothing and the id stayed everywhere.
- Second bug in the same statement: the fill UPDATE bound album/year as ?5/?6, which clash with the title parameters, so a fill that carried an album could drop the title.

## YTTITLE-D4F7: fix

- `sel_library_song_meta_fill` takes a new `create` argument (db.h, db.c -> `op.to`).
- user.c SEL_USER_META_FILL: when `create` is set, `INSERT OR IGNORE` a songs row (source/path split from the key) first. The insert is skipped when a sticker `origin=<key>` sits on another key, which means a saved local file already owns that link (same guard as scan.c `origin_owned`).
- Album/year now bind as ?10/?11.
- engine.c: `wq_meta_fill_run` passes `op->u2`. `chapters_poll` sets `op->u2 = origin_site_key(key)`, so only YouTube and the I285p sites create rows. The other META_FILL site keeps u2 = 0 (wq_new4 memsets the op).
- Existing rows: no migration. A row is created and titled on the next play, and `wq_meta_fill_done` (rc 2) refreshes the text cache and panels.

## TOASTFLICK-D4F7: root cause and fix

- desktop_ui.c `tv_overlay` hashes `song.path` into `tv_toast_key`. A key change restarts the 6 s Now Playing fade.
- A YouTube pipe reopen drops `song.path` for a frame, so the key flips between the empty hash and the real one, and the toast restarts again and again.
- Fix: when `song.path` is NULL or empty, keep the last key. Only a real song change restarts the toast.
- Text and MUI UIs have no such toast (grep for `toast`: tv_toast in desktop_ui.c only), so there are no twins to change.

## Verification

- `clang -fsyntax-only` with build/sdl/compile_commands.json flags: user.c, db.c, engine.c, desktop_ui.c and scan_meta_cheap_test.c, all rc 0.
- ctest `library-scan-meta-cheap` (tests/library/scan_meta_cheap_test.c) is extended. Without create, no row is made. With create, a missing `youtube:` key gets a row with the title and album, and `sel_library_song_title` returns the title. NOT RUN: this task builds nothing.
- Unverified: what makes `song.path` go empty (assumed to be the pipe reopen, not traced). If the path alternates between two non-empty values, the toast fix does not cover it.

## Next

- Build, then run ctest `library-scan-meta-cheap`.
- Mac live check: play a YouTube link from history. The queue, history and library show its title within a few seconds, and the Now Playing toast shows once.
