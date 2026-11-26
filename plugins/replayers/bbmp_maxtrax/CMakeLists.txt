# bbmp maxtrax replayer (I710k): .mxtx, bbmp's csrc/amiga/maxtrax_engine over ScummVM's MaxTrax player and Paula (GPL 3 or later,
# third_party/bbmp_maxtrax). GPL, so its own loadable module behind SELECTA_GPL_PLUGINS; the MIT core never links it.
# Host only here: the engine is C++17 on ScummVM-shaped headers; Amiga status in the ledger row I710k.
enable_language(CXX)
set(MX_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_maxtrax")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_maxtrax with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_MAXTRAX_T sel_seg_bbmp_maxtrax)
  set(BBMP_MAXTRAX_KIND "")
  set(BBMP_MAXTRAX_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_MAXTRAX_CXXLIBS stdc++ m)
else()
  set(BBMP_MAXTRAX_T sel_module_bbmp_maxtrax)
  set(BBMP_MAXTRAX_KIND MODULE)
  set(BBMP_MAXTRAX_MANIFEST "")
  set(BBMP_MAXTRAX_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_maxtrax 1 ${BBMP_MAXTRAX_KIND} adapter.c probe.c shim.cpp "${MX_DIR}/maxtrax_engine.cpp"
  "${MX_DIR}/audio/mods/maxtrax.cpp" "${MX_DIR}/audio/mods/paula.cpp"
  ${BBMP_MAXTRAX_MANIFEST} THIRD_PARTY_INCLUDES "${MX_DIR}" "${MX_DIR}/shim")
if(SEL_AMIGA)
  target_compile_options(${BBMP_MAXTRAX_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
target_compile_definitions(${BBMP_MAXTRAX_T} PRIVATE ENABLE_KYRA)  # ScummVM compiles maxtrax.h only with this
target_compile_options(${BBMP_MAXTRAX_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
target_link_libraries(${BBMP_MAXTRAX_T} PRIVATE ${BBMP_MAXTRAX_CXXLIBS})
set_target_properties(${BBMP_MAXTRAX_T} PROPERTIES CXX_STANDARD 17)
