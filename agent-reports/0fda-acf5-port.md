# ACF5-PORT: persistent yt-dlp resolver on the shared yt-dlp layer

Agent a06b7b45, 2026-11-26. Branch `worktree-agent-a06b7b45a94352089`, code commit `4926d3fa6` (on top of main 433c7e10f). Not merged.

Design implemented: `thoughts/shared/designs/2026-11-23-i285g-youtube-video.md` section 11 (persistent resolver) and
`2026-11-24-i285p-ytdlp-sites.md` section 5 (URL form of the request, one resolver per app process).

## What changed

- `plugins/shared/source/ytdlp_resolver.py` (new): the old YouTube-only script moved to the shared layer. Request is
  `{"op":"play","arg":<id|https URL>,"login":..,"start":N,"info":<spool path|"">}`; argv mirrors the one-shot pipe,
  including `--write-info-json -o infojson:<spool>` on a first play (I285o3 chapters). Rejects args that fail the id or
  https charset regex (hand test: `--exec=x` gets no reply).
- `plugins/shared/source/ytdlp.c`: `ytr_start()` (no-op on `__amigaos__`) launched from `ytdlp_warm_once()` and
  `ytdlp_play_url()`; socket `$TMPDIR/selecta-ytr-<pid>.sock` (TMPDIR only if absolute, no quote, <=70 chars, else /tmp).
  Play pipe now defines `y()` = `printf <json> | nc -U sock || yt-dlp <same args>`; arg or spool with `"` or `\` skips the
  resolver. Login name via new `login_index()` shared with `ytdlp_login_flag`.
- `plugins/shared/CMakeLists.txt`: generates `ytdlp_resolver_py.h` (byte array) into the binary dir.
- `src/library/source.c`: redirect re-resolve buffer `again[1024]` to `[4096]` (pipe is longer now).
- `tests/net/youtube_pipe.cmake`: case 6 (python fake yt-dlp with a `yt_dlp` package): second play goes through the
  resolver with the info JSON args; resolver exits after the owner dies.

## Verification

- Protocol hand test against the real script (scratchpad `acf5/proto.sh`): ping, id + login + info, bandcamp URL with
  start 30, bad arg rejected. PASS.
- Syntax check (`cc -fsyntax-only -Werror` ytdlp.c, `-fsyntax-only` source.c, python ast) queued in the buildq light lane
  on a `git archive` of 4926d3fa6: result
  `/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad/acf5-syntax.rc`
  (log `acf5-syntax.rc.log`, prints SYNTAX_OK on pass). Not run yet when this report was written: UNVERIFIED.
- No build, no ctest run (brief).

## Tests to run in the combined build

- `youtube-pipe` (cases 1-6; case 6 is new).
- Callers reached: `ctest -N | grep -iE 'ytdlp|youtube|bandcamp|mixcloud'` (youtube.c, ytdlp_site.inc, bandcamp.c,
  mixcloud.c all call `ytdlp_play_url`).

## Shortcuts and open items

- No resolver `json` op for search (design section 5 / row P6); search still spawns yt-dlp.
- One https URL charset regex instead of the per-site host table (comment in the .py).
- Pipe length not measured; 4096 is a margin, not a measurement.
- Design section 11 text still names `plugins/sources/youtube/ytdlp_resolver.py`; path is now `plugins/shared/source/`.
- Old branch `worktree-agent-acf5e2e8c1d5c5f47` and its worktree: abandon after this merges (reaper shows it STALE).
- Ledger row ACF5-PORT updated in the main checkout's `thoughts/spot/todos.md` (the worktree copy has no such row).
- Scratch left: `scratchpad/acf5/` (small; the queued syntax check needs it). Delete after the rc is read.
