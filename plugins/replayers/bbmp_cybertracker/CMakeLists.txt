# bbmp cybertracker replayer (I710g): CyberTracker C64 songs (.ct). The engine is bbmp's csrc/retro/cybertracker_engine.cpp
# (GPL-3.0-or-later), a clean-room driver that runs the user's own CyberTracker 1.01 disk image on a 6502 + reSIDfp SID (libresidfp, GPL-2).
# Built unchanged with Selecta's glue (third_party/bbmp_cybertracker/bcybertracker_glue.cpp). GPL, so its own loadable module under
# SELECTA_GPL_PLUGINS. Host only: C++17 engine (exemption in row I710g). The tracker is not shipped.
enable_language(CXX)
set(BBCT_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_cybertracker")
set(BBCT_RESID "${PROJECT_SOURCE_DIR}/third_party/libresidfp/src")
file(GLOB BBCT_RESID_SOURCES CONFIGURE_DEPENDS ${BBCT_RESID}/*.cpp ${BBCT_RESID}/residfp/*.cpp ${BBCT_RESID}/resample/*.cpp)
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_cybertracker with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_CYBERTRACKER_T sel_seg_bbmp_cybertracker)
  set(BBMP_CYBERTRACKER_KIND "")
  set(BBMP_CYBERTRACKER_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_CYBERTRACKER_CXXLIBS stdc++ m)
else()
  set(BBMP_CYBERTRACKER_T sel_module_bbmp_cybertracker)
  set(BBMP_CYBERTRACKER_KIND MODULE)
  set(BBMP_CYBERTRACKER_MANIFEST "")
  set(BBMP_CYBERTRACKER_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_cybertracker 1 ${BBMP_CYBERTRACKER_KIND} adapter.c probe.c "${BBCT_DIR}/bcybertracker_glue.cpp" ${BBCT_RESID_SOURCES}
  ${BBMP_CYBERTRACKER_MANIFEST} THIRD_PARTY_INCLUDES "${BBCT_DIR}" "${BBCT_RESID}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_CYBERTRACKER_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
set_source_files_properties("${BBCT_DIR}/bcybertracker_glue.cpp" ${BBCT_RESID_SOURCES} PROPERTIES COMPILE_OPTIONS "-w;-fvisibility=hidden")
target_link_libraries(${BBMP_CYBERTRACKER_T} PRIVATE ${BBMP_CYBERTRACKER_CXXLIBS})
set_target_properties(${BBMP_CYBERTRACKER_T} PROPERTIES CXX_STANDARD 17)
