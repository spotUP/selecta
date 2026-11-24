# I285a YouTube source

Branch i285a (worktree /Users/spot/Code/MusicPlayer-i285a). Plan sections 2, 3, 5.

Built: plugin plugins/sources/youtube/youtube.c (kind 7, globbed, desktop only). Source `youtube`, SEL_SOURCE_REMOTE|STREAMS,
uses the existing `search` and `play_url` hooks (the plan's new function pointers already exist as search/play_url).
search: `yt-dlp --dump-single-json --flat-playlist ytsearch25:<query>`; play_url: `yt-dlp -f bestaudio[ext=webm]/bestaudio -g --no-playlist <id>`.
parse/url/path_in for youtube.com, music.youtube.com, youtu.be. Query is shell-single-quoted. Missing yt-dlp: search -1, stderr hint.
Test: tests/net/youtube_search.cmake (ctest youtube-search): fake yt-dlp on PATH, no network. PASS run by hand with cmake -P
(argv incl. a quote, 2 video rows, channel entry dropped, SOURCESEARCH sentinel, search_failed without yt-dlp).

Defaults taken: Q-YT-1 Opus/WebM first, Q-YT-2 songs only, Q-YT-3 pinned rows are normal songs.

Not done / unverified: ctest registration not run through ctest itself; play_url (resolve) untested; no helper timeout (only
--socket-timeout); no new stats (STAT_SOURCE_SEARCHES exists; yt_dlp_runs, youtube_state, STAT_SOURCE_RESOLVES not added);
no YouTube Music chip; OPEN <youtube url> routing through path_in not wired; no UI chip / install hint; no Amiga exclusion beyond CMake.
Next: stats + resolve test + OPEN url routing, then UI chip.
