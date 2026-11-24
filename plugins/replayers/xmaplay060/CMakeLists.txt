# xmaplay060: HippoPlayer-68k xmaplay060.s (MIT) as the Amiga LoadSeg module Players/sel_xmaplay060 (I1503H, kplayer pattern).
# Assembled the way HippoPlayer's Makefile does (vasm -m68000 -no-opt -Fbin); the flat binary is embedded and jumped into
# by ../hippo_native/hn_common.c. The source includes misc/eagleplayer.i, exec_lib.i and friends: put HippoPlayer's
# include tree in third_party/hippo_native_include (added in I1503H-INC; vasm needs -ldots -DTEST=0 like HippoPlayer's Makefile).
find_program(SEL_VASM vasmm68k_mot HINTS /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the xmaplay060 replayer is not built")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/devices/ahi.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/devices/ahi.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/devices/ahi_lib.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/devices/ahi_lib.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/libraries/amigus.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/libraries/amigus.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/libraries/amigus_lib.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/libraries/amigus_lib.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/libraries/timer_lib.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/libraries/timer_lib.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/devices/timer.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/devices/timer.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include/libraries/expansion_lib.i")
  message(WARNING "xmaplay060 replayer not built: third_party/hippo_native_include/libraries/expansion_lib.i is missing (AHI SDK headers, not in the repo)")
  return()
endif()
set(HN_DIR "${PROJECT_SOURCE_DIR}/third_party/xmaplay060")
set(HN_BIN "${CMAKE_CURRENT_BINARY_DIR}/xmaplay060.bin")
set(HN_C "${CMAKE_CURRENT_BINARY_DIR}/xmaplay060_blob.c")
add_custom_command(OUTPUT "${HN_BIN}"
  COMMAND "${SEL_VASM}" -quiet -m68020 -no-opt -Fbin -ldots -DTEST=0 -I "${HN_DIR}" -I "${PROJECT_SOURCE_DIR}/third_party/hippo_native_include"
    -I "${CMAKE_CURRENT_SOURCE_DIR}/../kplayer/asm-include" -I "${AMIGA_GCC_ROOT}/m68k-amigaos/ndk-include"
    -o "${HN_BIN}" "${HN_DIR}/xmaplay060.s"
  DEPENDS "${HN_DIR}/xmaplay060.s"
  COMMENT "Assembling xmaplay060")
add_custom_command(OUTPUT "${HN_C}"
  COMMAND "${CMAKE_COMMAND}" -DIN="${HN_BIN}" -DOUT="${HN_C}" -DNAME=xmaplay060 -P "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  DEPENDS "${HN_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding xmaplay060")
sel_add_plugin(xmaplay060 1 adapter.c ../hippo_native/hn_common.c probe.c "${HN_C}" AMIGA_MANIFEST probe.c)
