# beathoven: own shim third_party/beathoven/beathoven_shim.s as the Amiga LoadSeg module Players/sel_beathoven (I1503H-C11, kplayer pattern).
# Assembled with vasm -m68000 -Fbin and embedded; ../hippo_native/hn_common.c jumps into it. Needs no includes.
# vasm 2.0b pinned first: Homebrew 2.0d breaks -nocase (I1503H-C3)
find_program(SEL_VASM vasmm68k_mot HINTS "${AMIGA_GCC_ROOT}/bin" "$ENV{HOME}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the beathoven replayer is not built")
  return()
endif()
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/beathoven")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/beathoven.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/beathoven_blob.c")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" -quiet -m68000 -no-opt -Fbin -ldots -I "${HN_DIR}" -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include"
    -I "${CMAKE_CURRENT_SOURCE_DIR}/../kplayer/asm-include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include"
    -o "${HN_BIN}" "${HN_DIR}/beathovenproreplay.asm"
  DEPENDS "${HN_DIR}/beathovenproreplay.asm"
  COMMENT "Assembling beathoven")
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=beathoven -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding beathoven")
sel_add_plugin(beathoven 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" AMIGA_MANIFEST probe.c)
