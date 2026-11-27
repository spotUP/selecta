# YT index + seek (YT-IDS-D4F7 desktop half, YT-SEEK-D4F7)

Branch worktree-agent-ac5b574b9e047c5c0, commit d462d0ac1. NOT built, NOT run (no build go). Syntax check clean (cc -fsyntax-only -Wall -Wextra) on desktop_ui.c and ytdlp.c.

## Off-by-one (design 2026-11-02-I994 section 6, PLAY_CONTEXT hits)
- Cause: desktop online_event appended every search event. A cached or held section was re-emitted, then the fresh landing appended again, so on_row index k drifted from the engine hit index.
- Fix: on_row keeps its source (SEL_SRC_KEY). SEL_SRC_HIT_INDEX 0 drops that source's earlier rows and rewrites row 0 in place; higher index appends after the section; search_done trims the section to SRC_COUNT.
- Test: no dui test added (budget). Wanted: tests/dui/search_youtube.cmake with a refresh, assert dump "online scope=... rows=N" unchanged.

## Seek (design 2026-11-24-i285p-ytdlp-sites.md, pipe seek / seek hold)
- Measured with CLI + fake yt-dlp: hit path is youtube:<id> (a ruled out); engine SEEK works and passes --download-sections *5- (c not the cause); SRC_DURATION=0 and STATUS duration_ms=0 for every hit (b confirmed).
- Cause: plugins/shared/source/ytdlp.c called row_ext (carries duration) only for site->ext; the YouTube g_site has ext=0, so the yt-dlp search path lost durations; footer_bar_pointer ignores the bar when duration_ms is 0.
- Fix: every site uses row_ext; album only for ext sites.
- Test: tests/net/youtube_pipe.cmake new case asserts SRC_DURATION=300 and 240 on yt-dlp search hits (SELECTA_YTMUSIC=0).
- Unchecked: YTMusic path durations; hit_len is set only for the first pinned hit (search_pin_keys), so later queued hits may still have no length.

## Ledger text (write blocked by worktree isolation)
- YT-IDS-D4F7: desktop half d462d0ac1: online_event replaces section by SEL_SRC_HIT_INDEX, search_done trims to SRC_COUNT; unbuilt, dui test pending.
- YT-SEEK-D4F7: cause yt-dlp search dropped durations for non-ext sites (YouTube), song length 0, seek bar dead; fix d462d0ac1 ytdlp.c row_ext always; test youtube_pipe.cmake SRC_DURATION case; unbuilt.
