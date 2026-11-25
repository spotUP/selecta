# Mixcloud source plugin (row I285p-P3, design 2026-11-24-i285p-ytdlp-sites): search through curl (public API), play and playlists through yt-dlp.
# Built for the Amiga too (no child process there: search_ready 0, play 0), so the slot list stays one list.
sel_add_plugin(mixcloud 7 mixcloud.c)
target_link_libraries(sel_plugin_mixcloud PUBLIC selecta_shared_curlsite)
