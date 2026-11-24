# bbmp WonderSwan replayer (I710z): .wsr, bbmp's csrc/console/wsr_engine over Mednafen's WonderSwan emulation (foo_input_wsr form,
# via rePlayer), all in third_party/bbmp_wsr. Four Mednafen files are GPL 2 only, so the module is GPL and sits behind
# SELECTA_GPL_PLUGINS. Host only: C++17 emulator that forks scan workers; no Amiga module path (exemption in ledger row I710z).
enable_language(CXX)
set(WSR_DIR "${PROJECT_SOURCE_DIR}/third_party/bbmp_wsr")
set(WSR_MDFN "${WSR_DIR}/mednafen")
set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
# Amiga: LoadSeg module sel_seg_bbmp_wsr with the probe.c manifest (I1503A).
if(SEL_AMIGA)
  set(BBMP_WSR_T sel_seg_bbmp_wsr)
  set(BBMP_WSR_KIND "")
  set(BBMP_WSR_MANIFEST AMIGA_MANIFEST probe.c)
  set(BBMP_WSR_CXXLIBS stdc++ m)
else()
  set(BBMP_WSR_T sel_module_bbmp_wsr)
  set(BBMP_WSR_KIND MODULE)
  set(BBMP_WSR_MANIFEST "")
  set(BBMP_WSR_CXXLIBS ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
endif()
sel_add_plugin(bbmp_wsr 1 ${BBMP_WSR_KIND} adapter.c probe.c shim.cpp "${WSR_DIR}/wsr_engine.cpp"
  "${WSR_MDFN}/error.cpp" "${WSR_MDFN}/sound/Blip_Buffer.cpp"
  "${WSR_MDFN}/wswan/interrupt.cpp" "${WSR_MDFN}/wswan/main.cpp" "${WSR_MDFN}/wswan/memory.cpp"
  "${WSR_MDFN}/wswan/sound.cpp" "${WSR_MDFN}/wswan/v30mz.cpp" "${WSR_MDFN}/wswan/tcache.cpp" "${WSR_MDFN}/wswan/gfx.cpp"
  ${BBMP_WSR_MANIFEST} THIRD_PARTY_INCLUDES "${WSR_DIR}" "${WSR_MDFN}")
if(SEL_AMIGA)
  target_compile_options(${BBMP_WSR_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
endif()
# gfx.cpp runs the CPU line by line: its v30mz_execute calls go to the engine, which skips the waiting for the next interrupt.
set_source_files_properties("${WSR_MDFN}/wswan/gfx.cpp" PROPERTIES COMPILE_DEFINITIONS "v30mz_execute=v30mz_execute_hooked")
target_compile_definitions(${BBMP_WSR_T} PRIVATE LSB_FIRST MDFN_DISABLE_PICPIE_ERRWARN)
target_compile_options(${BBMP_WSR_T} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-w>)
target_link_libraries(${BBMP_WSR_T} PRIVATE ${BBMP_WSR_CXXLIBS})
set_target_properties(${BBMP_WSR_T} PROPERTIES CXX_STANDARD 17)
