# bbmp SCC-Musixx replayer (I710am): SCC-Musixx songs (.sng, MSX, Konami SCC) through bbmp's csrc/retro/smx_engine.cpp (GPL-3.0-or-later, clean room) on
# emu2212 (MIT). GPL, so its own loadable module under SELECTA_GPL_PLUGINS. Host only: C++17 engine (exemption in row I710am).
enable_language(CXX)
set(BBSMX_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_smx")
if(SEL_AMIGA) # I1503A: LoadSeg module Players/sel_bbmp_smx, the registry links manifest.c only
  sel_add_plugin(bbmp_smx 1 adapter.c shim.cpp "${BBSMX_DIR}/smx_engine.cpp" "${BBSMX_DIR}/emu2212.c" AMIGA_MANIFEST manifest.c THIRD_PARTY_INCLUDES "${BBSMX_DIR}")
  target_compile_options(sel_seg_bbmp_smx PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions> $<$<COMPILE_LANGUAGE:CXX>:-w>)
  set_target_properties(sel_seg_bbmp_smx PROPERTIES CXX_STANDARD 17)
  target_link_libraries(sel_seg_bbmp_smx PRIVATE stdc++ m)
  return()
endif()
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# -ffp-contract=off: the engine's resampling is checked bit for bit by bbmp; no fused multiply-add.
sel_add_plugin(bbmp_smx 1 MODULE adapter.c shim.cpp "${BBSMX_DIR}/smx_engine.cpp" "${BBSMX_DIR}/emu2212.c" THIRD_PARTY_INCLUDES "${BBSMX_DIR}")
set_source_files_properties("${BBSMX_DIR}/smx_engine.cpp" "${BBSMX_DIR}/emu2212.c" shim.cpp PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off")
target_link_libraries(sel_module_bbmp_smx PRIVATE ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
set_target_properties(sel_module_bbmp_smx PROPERTIES CXX_STANDARD 17)
