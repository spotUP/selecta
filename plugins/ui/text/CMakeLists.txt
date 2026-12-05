# Text UI: cell grid with diff flush, key parser, theme tokens (pure C99) and
# the POSIX terminal device (the only file with OS headers, rule 3).
add_library(selecta_textui STATIC grid.c quote.c sizeprobe.c locale.c "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast/boingcast.c")
# One terminal device and one spawner per OS family (rule 3, rule 7); the BoingCast ARexx send is Amiga only.
if(SEL_AMIGA)
  target_sources(selecta_textui PRIVATE amiga/term.c amiga/spawn.c "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast/boingcast_amiga.c")
else()
  target_sources(selecta_textui PRIVATE posix/term.c posix/spawn.c)
endif()
target_include_directories(selecta_textui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast")

# The UI plugin entry (row I60); the shell reaches it through the registry.
if(SEL_AMIGA)
  # I1378b: text_ui is the LoadSeg module Players/sel_text_ui; the executables link only manifest.c. The module carries
  # its own grid, terminal and UI model sources (selecta_textui_seg, selecta_uimodel_seg: no selecta_core); the engine
  # symbols it needs come through the host import table (cmake/amiga_seg_imports.txt).
  add_library(selecta_textui_seg STATIC grid.c quote.c sizeprobe.c locale.c amiga/term.c amiga/spawn.c "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast/boingcast.c" "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast/boingcast_amiga.c")
  target_include_directories(selecta_textui_seg PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/plugins/shared/boingcast")
  sel_add_plugin(text_ui 5 text_ui.c MANIFEST manifest.c SEG_IMPORTS)
  target_link_libraries(sel_seg_text_ui PRIVATE selecta_textui_seg selecta_uimodel_seg)
else()
  sel_add_plugin(text_ui 5 text_ui.c)
  target_link_libraries(sel_plugin_text_ui PUBLIC selecta_textui)
endif()
# I1544e: the Jam panel reads the engine's jam state (src/engine/jam.h and its net/http_token.h).
if(SEL_AMIGA)
  target_include_directories(sel_seg_text_ui PRIVATE "${PROJECT_SOURCE_DIR}/src/engine" "${PROJECT_SOURCE_DIR}/src/library")
else()
  target_include_directories(sel_plugin_text_ui PRIVATE "${PROJECT_SOURCE_DIR}/src/engine" "${PROJECT_SOURCE_DIR}/src/library")
endif()
# keys, bindings, command line, palette and theme live in src/uimodel (DUI-P1-5), shared with the desktop UI.
target_link_libraries(selecta_textui PUBLIC selecta_core selecta_uimodel)
