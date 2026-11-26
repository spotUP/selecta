# bbmp musicline replayer (I710n): Musicline Editor (.ml). bbmp's csrc/musicline: replay routine LGPL-2.1-or-later (port of
# mlineplayer102.asm), Paula mixer and front end GPL-3.0-or-later, tables MIT (NostalgicPlayer), all in third_party/bbmp_musicline.
# The mixer is GPL, so the module sits behind SELECTA_GPL_PLUGINS like bbmp_fac; the MIT core never links it. Host only: C++17
# engine, no Amiga module path (exemption in ledger row I710n, RULES 4a).
enable_language(CXX)
set(BBML_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_musicline")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_musicline with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_MUSICLINE_T sel_seg_bbmp_musicline)
  set(BBMP_MUSICLINE_KIND "")
  set(BBMP_MUSICLINE_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_MUSICLINE_CXXLIBS stdc++ m)
else()
  set(BBMP_MUSICLINE_T sel_module_bbmp_musicline)
  set(BBMP_MUSICLINE_KIND MODULE)
  set(BBMP_MUSICLINE_MANIFEST "")
  set(BBMP_MUSICLINE_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_musicline 1 ${BBMP_MUSICLINE_KIND} adapter.c probe.c shim.cpp "${BBML_DIR}/mline_load.cpp" "${BBML_DIR}/mline_play.cpp"
  ${BBMP_MUSICLINE_MANIFEST} THIRD_PARTY_INCLUDES "${BBML_DIR}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_MUSICLINE_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
target_compile_options(${BBMP_MUSICLINE_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
target_link_libraries(${BBMP_MUSICLINE_T} PRIVATE ${BBMP_MUSICLINE_CXXLIBS})
set_target_properties(${BBMP_MUSICLINE_T} PROPERTIES CXX_STANDARD 17)
