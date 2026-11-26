# futureplayer: HippoPlayer-68k future_player.s (MIT) behind third_party/futureplayer/future_shim.s as Players/sel_futureplayer (I1503H-C10).
# Flat -Fbin blob with absolute longs: relocated at load by hippo_native/relocs.cmake (two-origin diff) + hn_common.c hn_reloc.
# Case-sensitive (no -nocase), no -DTEST. Include order matters: futureplayer, hippo_native_include (exec_lib.i shim) BEFORE the NDK.
find_program(SEL_VASM vasmm68k_mot HINTS "${AMIGA_GCC_ROOT}/bin" "$ENV{HOME}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the futureplayer replayer is not built")
  return()
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/relocs.cmake")
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/futureplayer")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/futureplayer.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/futureplayer_blob.c")
set(HN_VASM_FLAGS -quiet -m68000 -no-opt -Fbin -ldots -maxerrors=0 -I "${HN_DIR}"
  -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" ${HN_VASM_FLAGS} -o "${HN_BIN}" "${HN_DIR}/future_shim.s"
  DEPENDS "${HN_DIR}/future_shim.s" "${HN_DIR}/future_player.s"
  COMMENT "Assembling futureplayer")
hn_reloc_table(futureplayer "${HN_DIR}/future_shim.s" ${HN_VASM_FLAGS})
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=futureplayer -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding futureplayer")
sel_add_plugin(futureplayer 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" "${HN_RELOC_C}" AMIGA_MANIFEST probe.c)
