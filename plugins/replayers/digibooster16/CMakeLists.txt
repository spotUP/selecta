# digibooster16: HippoPlayer-68k DigiBooster16.s (MIT) as the Amiga LoadSeg module Players/sel_digibooster16 (I1503H, kplayer pattern).
# Assembled the way HippoPlayer's Makefile does (vasm -m68000 -no-opt -Fbin); the flat binary is embedded and jumped into
# by ../hippo_native/hn_common.c. The source includes misc/eagleplayer.i, exec_lib.i and friends: put HippoPlayer's
# include tree in third_party/hippo_native_include (added in I1503H-INC; vasm needs -ldots -DTEST=0 like HippoPlayer's Makefile).
# vasm 2.0b pinned first: Homebrew 2.0d breaks -nocase (I1503H-C3)
find_program(SEL_VASM vasmm68k_mot HINTS "${AMIGA_GCC_ROOT}/bin" "$ENV{HOME}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the digibooster16 replayer is not built")
  return()
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/relocs.cmake")
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/digibooster16")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/digibooster16.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/digibooster16_blob.c")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" -quiet -m68020 -no-opt -Fbin -ldots -DTEST=0 -I "${HN_DIR}" -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include"
    -I "${CMAKE_CURRENT_SOURCE_DIR}/../kplayer/asm-include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include"
    -o "${HN_BIN}" "${HN_DIR}/DigiBooster16.s"
  DEPENDS "${HN_DIR}/DigiBooster16.s"
  COMMENT "Assembling digibooster16")
set(HN_RELOC_PRE "\tsection\tcode,code_p\n")  # the source starts its own section
hn_reloc_table(digibooster16 "${HN_DIR}/DigiBooster16.s" -quiet -m68020 -no-opt -Fbin -ldots -DTEST=0 -I "${HN_DIR}"
  -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include" -I "${CMAKE_CURRENT_SOURCE_DIR}/../kplayer/asm-include"
  -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include")
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=digibooster16 -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding digibooster16")
sel_add_plugin(digibooster16 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" "${HN_RELOC_C}" AMIGA_MANIFEST probe.c)
