# ps3m: HippoPlayer-68k Hippo_PS3M3.s (MIT) behind third_party/ps3m/ps3m_shim.s as Players/sel_ps3m (I1503H-C7).
# Flat -Fbin blob with ~450 absolute longs: relocated at load by hippo_native/relocs.cmake (two-origin diff) + hn_common.c hn_reloc.
# Case-sensitive (no -nocase), no -DTEST. Include order matters: ps3m, hippo_native_include (exec_lib.i shim) BEFORE the NDK.
find_program(SEL_VASM vasmm68k_mot HINTS "${AMIGA_GCC_ROOT}/bin" "$ENV{HOME}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the ps3m replayer is not built")
  return()
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/relocs.cmake")
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/ps3m")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/ps3m.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/ps3m_blob.c")
set(HN_VASM_FLAGS -quiet -m68020 -no-opt -Fbin -ldots -maxerrors=0 -I "${HN_DIR}"
  -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" ${HN_VASM_FLAGS} -o "${HN_BIN}" "${HN_DIR}/ps3m_shim.s"
  DEPENDS "${HN_DIR}/ps3m_shim.s" "${HN_DIR}/Hippo_PS3M3.s"
  COMMENT "Assembling ps3m")
hn_reloc_table(ps3m "${HN_DIR}/ps3m_shim.s" ${HN_VASM_FLAGS})
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=ps3m -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding ps3m")
sel_add_plugin(ps3m 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" "${HN_RELOC_C}" AMIGA_MANIFEST probe.c)
