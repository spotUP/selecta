# hippo_player(<name> <source .s/.asm file name in third_party/<name>>): assembles the HippoPlayer replayer the way its
# Makefile does (vasm -m68000 -no-opt -Fbin, -DTEST=0) and registers the LoadSeg plugin like kplayer (I427e4): the
# registry links only probe.c (manifest), Players/sel_<name> holds adapter.c, hippo.c and the blob.
find_program(SEL_VASM vasmm68k_mot HINTS /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
function(hippo_player NAME SRC)
  if(NOT SEL_VASM)
    message(WARNING "vasmm68k_mot not found: the ${NAME} replayer (Amiga) is not built")
    return()
  endif()
  set(HP_DIR "${PROJECT_SOURCE_DIR}/third_party/${NAME}")
  set(HP_COMMON "${PROJECT_SOURCE_DIR}/plugins/replayers/hippo_common")
  set(HP_BIN "${CMAKE_CURRENT_BINARY_DIR}/${NAME}.bin")
  set(HP_C "${CMAKE_CURRENT_BINARY_DIR}/${NAME}_blob.c")
  add_custom_command(OUTPUT "${HP_BIN}"
    COMMAND "${SEL_VASM}" -quiet -m68000 -no-opt -Fbin -DTEST=0
      -I "${HP_COMMON}/asm-include" -I "${HP_DIR}" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include"
      -o "${HP_BIN}" "${HP_DIR}/${SRC}"
    DEPENDS "${HP_DIR}/${SRC}"
    COMMENT "Assembling ${NAME}")
  add_custom_command(OUTPUT "${HP_C}"
    COMMAND "${CMAKE_COMMAND}" -DIN="${HP_BIN}" -DOUT="${HP_C}" -DSYM=sel_${NAME} -P "${HP_COMMON}/bin2c.cmake"
    DEPENDS "${HP_BIN}" "${HP_COMMON}/bin2c.cmake"
    COMMENT "Embedding ${NAME}")
  # The plugin targets are sel_seg_/sel_plugin_<name>, never <name>: the include root goes through sel_add_plugin.
  sel_add_plugin(${NAME} 1 adapter.c "${HP_COMMON}/hippo.c" probe.c "${HP_C}" AMIGA_MANIFEST probe.c
    THIRD_PARTY_INCLUDES "${HP_COMMON}")
endfunction()
