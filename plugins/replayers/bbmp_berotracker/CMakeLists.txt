# bbmp berotracker replayer (I710b): BeRoTracker songs (.brt). The engine is bbmp's csrc/berotracker/bbmp-berotracker.cpp (GPL-3.0-or-later),
# a clean-room replayer, included unchanged by third_party/bbmp_berotracker/brt_engine.cpp (main renamed, C API added). Built with
# -ffp-contract=off as bbmp's build script does. GPL, so its own loadable module under SELECTA_GPL_PLUGINS; the MIT core never links it.
# Host only: C++17 engine with x87 long double arithmetic, no Amiga module path (exemption in row I710b).
enable_language(CXX)
set(BBBRT_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_berotracker")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_berotracker with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_BEROTRACKER_T sel_seg_bbmp_berotracker)
  set(BBMP_BEROTRACKER_KIND "")
  set(BBMP_BEROTRACKER_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_BEROTRACKER_CXXLIBS stdc++ m)
else()
  set(BBMP_BEROTRACKER_T sel_module_bbmp_berotracker)
  set(BBMP_BEROTRACKER_KIND MODULE)
  set(BBMP_BEROTRACKER_MANIFEST "")
  set(BBMP_BEROTRACKER_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_berotracker 1 ${BBMP_BEROTRACKER_KIND} adapter.c probe.c "${BBBRT_DIR}/brt_engine.cpp" ${BBMP_BEROTRACKER_MANIFEST} THIRD_PARTY_INCLUDES "${BBBRT_DIR}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_BEROTRACKER_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
set_source_files_properties("${BBBRT_DIR}/brt_engine.cpp" PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off")
target_link_libraries(${BBMP_BEROTRACKER_T} PRIVATE ${BBMP_BEROTRACKER_CXXLIBS})
set_target_properties(${BBMP_BEROTRACKER_T} PROPERTIES CXX_STANDARD 17)
if(SEL_AMIGA)
  target_compile_definitions(${BBMP_BEROTRACKER_T} PRIVATE BRT_DOUBLE=1 BRT_X87=0)  # no x87 on 68k: double fallback (brt_engine :17,:45-53)
endif()
