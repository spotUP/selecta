# YouTube source plugin (row I285a, plan 2026-10-26-youtube-source): search and stream URL through the user's yt-dlp. Desktop only.
if(NOT SEL_AMIGA)
  sel_add_plugin(youtube 7 youtube.c)
  target_link_libraries(sel_plugin_youtube PUBLIC selecta_shared_source)
endif()
