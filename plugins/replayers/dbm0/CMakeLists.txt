# dbm0: HippoPlayer-68k dbm0_shim.s (MIT) as the Amiga LoadSeg module Players/sel_dbm0 (I1503H, kplayer pattern).
# Assembled the way HippoPlayer's Makefile does (vasm -m68000 -no-opt -Fbin); the flat binary is embedded and jumped into
# by ../hippo_native/hn_common.c. The source includes misc/eagleplayer.i, exec_lib.i and friends: put HippoPlayer's
# NOTE -nocase needed (source mixes label case) and -DTEST=0 must NOT be passed (collides with its 'test = 0' under -nocase). include tree in third_party/hippo_native_include (added in I1503H-INC; vasm needs -ldots -DTEST=0 like HippoPlayer's Makefile).
# vasm 2.0b pinned first: Homebrew 2.0d breaks -nocase (I1503H-C3)
find_program(SEL_VASM vasmm68k_mot HINTS "${AMIGA_GCC_ROOT}/bin" "$ENV{HOME}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the dbm0 replayer is not built")
  return()
endif()
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/dbm0")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/dbm0.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/dbm0_blob.c")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" -quiet -nocase -m68020 -no-opt -Fbin -ldots -I "${HN_DIR}" -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include"
    -I "${CMAKE_CURRENT_SOURCE_DIR}/../kplayer/asm-include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include"
    -o "${HN_BIN}" "${HN_DIR}/dbm0_shim.s"
  DEPENDS "${HN_DIR}/dbm0_shim.s" "${HN_DIR}/DBM0player_v2.16.s"
  COMMENT "Assembling dbm0")
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=dbm0 -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding dbm0")
sel_add_plugin(dbm0 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" AMIGA_MANIFEST probe.c)
