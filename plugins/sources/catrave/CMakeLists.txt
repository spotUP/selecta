# Cat Rave mix browser source plugin (row I285r). Uses only the host's net and catalogue services. Desktop only: plays through the YouTube pipe.
if(NOT SEL_AMIGA)
  sel_add_plugin(catrave 7 catrave.c)
  target_link_libraries(sel_plugin_catrave PUBLIC selecta_shared_source)
endif()
