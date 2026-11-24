# bbmp spu replayer (I710y): PlayStation SPU logs (.spu). The engine is bbmp's csrc/console/spu_engine.cpp (GPL-2.0-or-later) on the
# P.E.Op.S. SPU of the Audio Overload SDK (third_party/bbmp_spu/peops, GPL-2.0-or-later, built as C: spu.c includes its siblings).
# GPL, so its own loadable module under SELECTA_GPL_PLUGINS; the MIT core never links it. Host only: C++17 engine, no Amiga
# module path (exemption in row I710y).
enable_language(CXX)
set(BBSPU_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_spu")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_spu with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_SPU_T sel_seg_bbmp_spu)
  set(BBMP_SPU_KIND "")
  set(BBMP_SPU_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_SPU_CXXLIBS stdc++ m)
else()
  set(BBMP_SPU_T sel_module_bbmp_spu)
  set(BBMP_SPU_KIND MODULE)
  set(BBMP_SPU_MANIFEST "")
  set(BBMP_SPU_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_spu 1 ${BBMP_SPU_KIND} adapter.c probe.c shim.cpp "${BBSPU_DIR}/peops/spu.c" ${BBMP_SPU_MANIFEST} THIRD_PARTY_INCLUDES "${BBSPU_DIR}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_SPU_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
set_source_files_properties("${BBSPU_DIR}/peops/spu.c" PROPERTIES COMPILE_OPTIONS "-w;-DLSB_FIRST=1")
target_compile_options(${BBMP_SPU_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
target_link_libraries(${BBMP_SPU_T} PRIVATE ${BBMP_SPU_CXXLIBS})
set_target_properties(${BBMP_SPU_T} PROPERTIES CXX_STANDARD 17)
