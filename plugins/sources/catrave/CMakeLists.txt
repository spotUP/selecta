# Cat Rave mix browser source plugin (row I285r). Uses only the host's net and catalogue services.
# I285s: also built for the Amiga (same as archiveorg); its rows play through the YouTube pipe, which needs the Amiga host relay (I285i).
sel_add_plugin(catrave 7 catrave.c)
target_link_libraries(sel_plugin_catrave PUBLIC selecta_shared_source)
