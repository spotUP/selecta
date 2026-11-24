# bbmp musicline replayer (I710n): Musicline Editor (.ml). bbmp's csrc/musicline: replay routine LGPL-2.1-or-later (port of
# mlineplayer102.asm), Paula mixer and front end GPL-3.0-or-later, tables MIT (NostalgicPlayer), all in third_party/bbmp_musicline.
# The mixer is GPL, so the module sits behind SELECTA_GPL_PLUGINS like bbmp_fac; the MIT core never links it. A loadable module on
# the host; on the Amiga (I1503A) the LoadSeg module Players/sel_bbmp_musicline, the registry linking only probe.c as the manifest.
enable_language(CXX)
set(BBML_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_musicline")
if(SEL_AMIGA)
  sel_add_plugin(bbmp_musicline 1 adapter.c shim.cpp probe.c "${BBML_DIR}/mline_load.cpp" "${BBML_DIR}/mline_play.cpp"
    AMIGA_MANIFEST probe.c THIRD_PARTY_INCLUDES "${BBML_DIR}")
  target_compile_options(sel_seg_bbmp_musicline PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
  set_target_properties(sel_seg_bbmp_musicline PROPERTIES CXX_STANDARD 17)
  target_link_libraries(sel_seg_bbmp_musicline PRIVATE stdc++)
else()
  set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
  sel_add_plugin(bbmp_musicline 1 MODULE adapter.c shim.cpp probe.c "${BBML_DIR}/mline_load.cpp" "${BBML_DIR}/mline_play.cpp"
    THIRD_PARTY_INCLUDES "${BBML_DIR}")
  target_compile_options(sel_module_bbmp_musicline PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
  target_link_libraries(sel_module_bbmp_musicline PRIVATE ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
  set_target_properties(sel_module_bbmp_musicline PROPERTIES CXX_STANDARD 17)
endif()
