# p61a: Photon P6112 playroutine (third_party/p61a, shim p61a_shim.s: all effects, p61system=1, lev6=1) as the Amiga LoadSeg module Players/sel_p61a (I1503H-C8, kplayer pattern).
# Assembled with vasm -m68000 -no-opt -Fbin; the flat binary (entries 0 init, 4 play, 8 end) is embedded and jumped into
# by ../hippo_native/hn_common.c. The shim includes P6112-Play.i and needs no OS include tree (it calls exec by LVO).
find_program(SEL_VASM vasmm68k_mot HINTS /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the p61a replayer is not built")
  return()
endif()
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/p61a")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/p61a.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/p61a_blob.c")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" -quiet -m68000 -no-opt -Fbin -ldots -I "${HN_DIR}"
    -o "${HN_BIN}" "${HN_DIR}/p61a_shim.s"
  DEPENDS "${HN_DIR}/p61a_shim.s"
  COMMENT "Assembling p61a")
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=p61a -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding p61a")
sel_add_plugin(p61a 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" AMIGA_MANIFEST probe.c)
