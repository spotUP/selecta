# Bandcamp source plugin (row I285p-P3, design 2026-11-24-i285p-ytdlp-sites): search scraped through curl, play and albums through yt-dlp.
# Built for the Amiga too (no child process there: search_ready 0, play 0), so the slot list stays one list.
sel_add_plugin(bandcamp 7 bandcamp.c)
target_link_libraries(sel_plugin_bandcamp PUBLIC selecta_shared_curlsite)
