# Included by CMake after the compiler modules (CMAKE_USER_MAKE_RULES_OVERRIDE, set in amiga-68020.cmake): drop the
# -fPIC / -fPIE flags GNU.cmake adds, which m68k-amigaos-as cannot assemble (I1503A).
foreach(lang C CXX ASM)
  set(CMAKE_${lang}_COMPILE_OPTIONS_PIC "")
  set(CMAKE_${lang}_COMPILE_OPTIONS_PIE "")
endforeach()
# m68k-amigaos GCC wraps -isystem headers in an implicit extern "C", so a C++ SYSTEM include dir broke every template in it
# ("template with C linkage": furnace, bsnes). C++ gets plain -I; C keeps -isystem (it silences -Werror in vendored headers).
set(CMAKE_INCLUDE_SYSTEM_FLAG_CXX "-I")
