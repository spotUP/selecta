# mdxmini replayer (I699): the mdxmini library (third_party/mdxmini, GPL-2.0-or-later, plain C) behind a RENDER adapter
# for Sharp X68000 .mdx songs (+ the .pdx sample bank next to them). GPL, so it only ever builds as a loadable module,
# and only when SELECTA_GPL_PLUGINS=ON; the core binaries never link it.
# Amiga: LoadSeg module (I1503A).
set(MDXMINI_DIR "${PROJECT_SOURCE_DIR}/third_party/mdxmini/src")

# Old-style C with its own warning set; the adapter keeps Selecta's. No USE_NLG (the NLG logger is not part of the build).
add_library(selecta_mdxmini STATIC
  "${MDXMINI_DIR}/mdx2151.c" "${MDXMINI_DIR}/mdxfile.c" "${MDXMINI_DIR}/mdxmini.c" "${MDXMINI_DIR}/mdxmml_ym2151.c"
  "${MDXMINI_DIR}/pcm8.c" "${MDXMINI_DIR}/pdxfile.c" "${MDXMINI_DIR}/ym2151.c")
target_include_directories(selecta_mdxmini SYSTEM PUBLIC "${MDXMINI_DIR}")
target_compile_options(selecta_mdxmini PRIVATE -w -fvisibility=hidden)
set_target_properties(selecta_mdxmini PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)
if(NOT SEL_AMIGA) # -fPIC makes m68k gas reject the GOT-relative lea; Amiga links statically into the LoadSeg module
  set_target_properties(selecta_mdxmini PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
if(SEL_AMIGA)
  # I1503A: an on-demand LoadSeg module Players/sel_mdxmini; the registry links only probe.c as the manifest (the arkos pattern).
  sel_add_plugin(mdxmini 1 adapter.c probe.c AMIGA_MANIFEST probe.c)
  target_link_libraries(sel_seg_mdxmini PRIVATE selecta_mdxmini m)
else()
  sel_add_plugin(mdxmini 1 MODULE adapter.c probe.c)
  target_link_libraries(sel_module_mdxmini PRIVATE selecta_mdxmini)
endif()
