# MUI custom class package: the sources are spotUP/up-mcc, the submodule at third_party/up-mcc (UPMCC-RESYNC; makerelease pins the same tree at amiga/vendor/up-mcc). Selecta builds only
# sel_mcc_static, the one archive the MUI plugin links; the UP-*.mcc libraries, UP-MCC.mcp, UP-Demo and the UP-MCC.lha package are
# built and shipped by the up-mcc repo itself.
#   src/map/  pure code, built on every target (host tests reach it)
#   src/*.c, src/class/  draw helpers and classes, Amiga only (they include MUI/Intuition headers)
# The source lists below are up-mcc's CMakeLists.txt (sel_mcc_static) at the pinned commit; update both when the pin moves.
# up-mcc vendors Selecta's uimodel/gui headers and sources (include/selecta, src/vendor); Selecta builds against its own instead.
sel_require_submodule(SELECTA_UPMCC_DIR third_party/up-mcc src/class/mui_aacycle_class.c)
set(MCC_DIR "${SELECTA_UPMCC_DIR}" CACHE INTERNAL "source tree of up-mcc")
set(MCC_MAP_SOURCES src/up_metrics.c src/map/mui_aa.c src/map/mui_aa_paint.c src/map/mui_aasel.c src/map/mui_aascr.c src/map/mui_aatip.c
  src/map/mui_theme_pure.c src/map/mui_theme.c src/map/mui_icons.c src/map/mui_fontprobe.c src/map/mui_log.c src/map/up_prefs_map.c
  src/map/up_origin.c src/map/up_store.c src/map/mui_aalistsel.c src/map/up_penspec.c src/map/up_specs.c)
set(MCC_AMIGA_SOURCES src/mui_aa_draw.c src/mui_aa_icon.c src/mui_aa_clip.c src/mui_aatip.c src/mui_aasbar.c
  src/class/mui_aabtn_class.c src/class/mui_aatext_class.c src/class/mui_aapanel_class.c src/class/mui_aatabs_class.c
  src/class/mui_aabalance_class.c src/class/mui_aaslider_class.c src/class/mui_aacycle_class.c src/class/mui_aalist_class.c
  src/class/mui_aascroller_class.c src/class/mui_aafield_class.c src/class/mui_aacheckmark_class.c src/class/mui_aaradio_class.c
  src/class/mui_aapopstring_class.c src/class/mui_aanumeric_class.c src/class/mui_aascale_class.c
  src/class/mui_aacolorfield_class.c src/class/mui_aapalette_class.c src/class/mui_aaimage_class.c src/class/mui_aamenu_class.c
  src/class/mui_aavirtgroup_class.c src/class/mui_aascrollgroup_class.c src/class/mui_aatextarea_class.c src/class/mui_aarect_class.c
  src/class/mui_aafloattext_class.c src/class/mui_aadial_class.c src/class/mui_aadirlist_class.c
  src/mui_text_lines.c src/mui_text_float.c src/mui_ftxt.c src/mui_aaedit.c
  src/class/mui_aapendisplay_class.c src/class/mui_aapenadjust_class.c src/class/mui_aaimagedisplay_class.c
  src/class/mui_aaimageadjust_class.c src/class/mui_aamenustrip_class.c)
set(MCC_SOURCES ${MCC_MAP_SOURCES} lib/support_lib.c)
if(SEL_AMIGA)
  list(APPEND MCC_SOURCES ${MCC_AMIGA_SOURCES})
endif()
list(TRANSFORM MCC_SOURCES PREPEND "${MCC_DIR}/")
# I651/I685e4: the baked Lucide button icons, from Selecta's own icon table and SVGs (cmake/host_bake_tools.cmake).
include(${PROJECT_SOURCE_DIR}/cmake/host_bake_tools.cmake)
sel_host_iconbake(MCC_ICONBAKE_EXE)
file(GLOB MCC_LUCIDE_SVGS "${PROJECT_SOURCE_DIR}/third_party/lucide/icons/*.svg")
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/mui_icons_baked.c"
  COMMAND "${MCC_ICONBAKE_EXE}" "${PROJECT_SOURCE_DIR}/include/selecta/gui/gui_icons.h" "${PROJECT_SOURCE_DIR}/third_party/lucide/icons"
    "${CMAKE_CURRENT_BINARY_DIR}/mcc_iconbake_unused.c" 24 --mui "${CMAKE_CURRENT_BINARY_DIR}/mui_icons_baked.c"
  DEPENDS "${MCC_ICONBAKE_EXE}" "${PROJECT_SOURCE_DIR}/include/selecta/gui/gui_icons.h" ${MCC_LUCIDE_SVGS}
  COMMENT "Baking the MUI icon bodies")
add_library(sel_mcc_static STATIC ${MCC_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/mui_icons_baked.c")
# Selecta's include/ ahead of up-mcc's, so its vendored selecta/ headers never shadow the real ones.
target_include_directories(sel_mcc_static BEFORE PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_include_directories(sel_mcc_static PUBLIC "${MCC_DIR}/include" "${MCC_DIR}/src" "${MCC_DIR}/src/map" "${MCC_DIR}/src/class")
target_link_libraries(sel_mcc_static PUBLIC selecta_uimodel selecta_gui)
# The classes are linked in: every UP_New* call (the plugin's too) goes to the static constructor, not MUI_NewObject on a .mcc on disk.
target_compile_definitions(sel_mcc_static PUBLIC UP_MCC_STATIC_CTORS)
# up-mcc's headers use _Static_assert (C11), which -std=c99 -pedantic rejects. PUBLIC, so every Selecta target that includes them
# (mui_ui, mui_map, tests) is compiled as C11 too; the rest of Selecta stays C99.
target_compile_features(sel_mcc_static PUBLIC c_std_11)
if(SEL_AMIGA)
  target_link_libraries(sel_mcc_static PUBLIC mui)
endif()

# Include roots of the check: the real target's INCLUDE_DIRECTORIES. Shared with the ctest entry in tests/CMakeLists.txt.
set(MCC_CHECK_ROOTS "$<JOIN:$<TARGET_PROPERTY:sel_mcc_static,INCLUDE_DIRECTORIES>,|>" CACHE INTERNAL "")
add_custom_target(mcc-include-check
  COMMAND "${CMAKE_COMMAND}" "-DMCC_DIR=${MCC_DIR}" "-DUI_DIR=${PROJECT_SOURCE_DIR}/plugins/ui/mui"
    "-DSDK_DIR=${PROJECT_SOURCE_DIR}/include/selecta"
    "-DROOTS=${MCC_CHECK_ROOTS}"
    -P "${PROJECT_SOURCE_DIR}/cmake/mcc_check_includes.cmake"
  VERBATIM COMMENT "Include check of the MUI class package")
add_dependencies(sdk-isolation mcc-include-check)
