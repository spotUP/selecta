# bbmp smufi replayer (I710t): Picatune 1 songs (.smufi). The engine is bbmp's csrc/retro/smufi_engine.cpp (GPL-3.0-or-later), a clean-room
# synthesizer tracker replayer with its own resampler; no other library. GPL, so its own loadable module under SELECTA_GPL_PLUGINS; the MIT
# core never links it. Host only: C++17 engine with x87 long double and glibc maths, no 68k build (exemption in row I710t).
enable_language(CXX)
set(BBSMUFI_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_smufi")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_smufi with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_SMUFI_T sel_seg_bbmp_smufi)
  set(BBMP_SMUFI_KIND "")
  set(BBMP_SMUFI_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_SMUFI_CXXLIBS stdc++ m)
else()
  set(BBMP_SMUFI_T sel_module_bbmp_smufi)
  set(BBMP_SMUFI_KIND MODULE)
  set(BBMP_SMUFI_MANIFEST "")
  set(BBMP_SMUFI_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_smufi 1 ${BBMP_SMUFI_KIND} adapter.c probe.c shim.cpp "${BBSMUFI_DIR}/smufi_engine.cpp"
  ${BBMP_SMUFI_MANIFEST} THIRD_PARTY_INCLUDES "${BBSMUFI_DIR}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_SMUFI_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
set_source_files_properties("${BBSMUFI_DIR}/smufi_engine.cpp" shim.cpp PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off")
target_link_libraries(${BBMP_SMUFI_T} PRIVATE ${BBMP_SMUFI_CXXLIBS})
set_target_properties(${BBMP_SMUFI_T} PROPERTIES CXX_STANDARD 17)
