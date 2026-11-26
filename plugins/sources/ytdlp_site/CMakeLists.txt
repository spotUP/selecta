# yt-dlp site source plugins (I285p-P2, design 2026-11-24-i285p-ytdlp-sites sections 2.3, 3.1): one thin wrapper per site over the
# shared template ytdlp_site.inc (a plugin may include only its own directory, so both wrappers and the template live here).
# Built for the Amiga too, where yt-dlp does not run: the sources stay hidden there (search_ready 0) until a relay serves them.
sel_add_plugin(soundcloud 7 soundcloud.c)
target_link_libraries(sel_plugin_soundcloud PUBLIC selecta_shared_ytdlp)
sel_add_plugin(vimeo 7 vimeo.c)
target_link_libraries(sel_plugin_vimeo PUBLIC selecta_shared_ytdlp)
