# I285b YouTube follow-up

Done and verified (ctest youtube-search passes, built via buildq, selecta-cli + sel_plugin_youtube):
1. Stats: new plugin hook tag SEL_SRC_STATS (tags.def 0x701d); sel_source_stats(id) in src/library/source.c reads it from the plugin hooks; CLI `@source_stats <id>` prints SOURCESTATS known/helper_runs/state. source_resolves already exists as STREAMSOURCE resolves=N.
2. Resolve test: tests/net/youtube_search.cmake, fake yt-dlp answers -g; three link forms resolve; missing yt-dlp gives state=missing.
3. OPEN of youtube.com / music.youtube.com / youtu.be URL: sel_song_key_of_url asks stream sources via path_in; engine cmd_OPEN uses the song key.
4. Helper timeout: 60 s perl alarm wrapper around yt-dlp (falls back to none without perl). UNVERIFIED: no test (needs 60 s hang).

Not done: item 5 (Search page YouTube chip on desktop + install hint).
Note: an earlier attempt added a trailing sel_source.stats field; reverted because 41 descriptors use positional init under -Werror.
