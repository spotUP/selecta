# YouTube source plugin (row I285a, plan 2026-10-26-youtube-source): search and stream URL through the user's yt-dlp.
# I285i: built for the Amiga too, where it plays only through the host relay (sources.youtube_relay).
sel_add_plugin(youtube 7 youtube.c)
target_link_libraries(sel_plugin_youtube PUBLIC selecta_shared_source)
