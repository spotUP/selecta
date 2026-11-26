# StoneTracker replayer (I710ae): .spm songs + .sps sample banks. The authors' no-OS StonePlayer_Hard.bin (a user system file, never shipped)
# runs on Musashi's 68020 (third_party/stonetracker_host, MIT) in a minimal Amiga with a software Paula. Permissive, so a core module.
# Amiga (I1503A): a LoadSeg module Players/sel_stonetracker, manifest probe.c (the arkos pattern); Musashi runs the bin there too (a later
# row I710aea may run it on the real CPU). Musashi's m68kmake generator is a host tool: when cross compiling it is built and run at
# configure time with the host compiler, so the Amiga build needs no host executable target.
set(ST_DIR "${PROJECT_SOURCE_DIR}/third_party/stonetracker_host")
set(ST_GEN "${CMAKE_CURRENT_BINARY_DIR}/musashi-gen")
file(MAKE_DIRECTORY "${ST_GEN}")
if(CMAKE_CROSSCOMPILING)
  find_program(ST_HOST_CC NAMES cc gcc clang REQUIRED NO_CMAKE_FIND_ROOT_PATH NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH NO_CMAKE_SYSTEM_PATH)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ST_DIR}/musashi/m68k_in.c" "${ST_DIR}/musashi/m68kmake.c")
  execute_process(COMMAND "${ST_HOST_CC}" -w -o "${ST_GEN}/m68kmake" "${ST_DIR}/musashi/m68kmake.c" RESULT_VARIABLE _st_rc ERROR_VARIABLE _st_err)
  if(_st_rc EQUAL 0)
    execute_process(COMMAND "${ST_GEN}/m68kmake" "${ST_GEN}" "${ST_DIR}/musashi/m68k_in.c" RESULT_VARIABLE _st_rc OUTPUT_QUIET ERROR_VARIABLE _st_err)
  endif()
  if(NOT _st_rc EQUAL 0)
    message(FATAL_ERROR "stonetracker: host m68kmake step failed: ${_st_err}")
  endif()
else()
  add_executable(st_m68kmake EXCLUDE_FROM_ALL "${ST_DIR}/musashi/m68kmake.c")
  target_compile_options(st_m68kmake PRIVATE -w) # vendored Musashi generator, same as stonetracker_host (GCC -Wtype-limits)
  add_custom_command(OUTPUT "${ST_GEN}/m68kops.c" "${ST_GEN}/m68kops.h"
    COMMAND st_m68kmake "${ST_GEN}" "${ST_DIR}/musashi/m68k_in.c" > /dev/null
    DEPENDS st_m68kmake "${ST_DIR}/musashi/m68k_in.c")
endif()
add_library(stonetracker_host STATIC EXCLUDE_FROM_ALL
  "${ST_DIR}/musashi/m68kcpu.c" "${ST_GEN}/m68kops.c" "${ST_DIR}/musashi/softfloat/softfloat.c"
  "${ST_DIR}/src/amiga_host.c" "${ST_DIR}/src/paula_soft.c" "${ST_DIR}/src/st_machine.c" "${ST_DIR}/src/st_dhuf.c")
target_include_directories(stonetracker_host PUBLIC "${ST_DIR}/src" PRIVATE "${ST_GEN}" "${ST_DIR}/musashi")
target_compile_definitions(stonetracker_host PRIVATE MUSASHI_CNF="m68kconf_host.h")
target_compile_options(stonetracker_host PRIVATE -w -fvisibility=hidden)
set_target_properties(stonetracker_host PROPERTIES C_STANDARD 99)
if(NOT SEL_AMIGA) # -fPIC makes m68k gcc 6.5 hit an internal compiler error; Amiga links statically
  set_target_properties(stonetracker_host PROPERTIES POSITION_INDEPENDENT_CODE ON)
else()
  set_target_properties(stonetracker_host PROPERTIES EXCLUDE_FROM_ALL OFF)
endif()

if(SEL_AMIGA)
  sel_add_plugin(stonetracker 1 adapter.c probe.c AMIGA_MANIFEST probe.c)
  target_link_libraries(sel_seg_stonetracker PRIVATE stonetracker_host m)
else()
  set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
  sel_add_plugin(stonetracker 1 MODULE adapter.c probe.c)
  target_link_libraries(sel_module_stonetracker PRIVATE stonetracker_host)
endif()
