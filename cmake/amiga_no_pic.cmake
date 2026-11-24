# Included by CMake after the compiler modules (CMAKE_USER_MAKE_RULES_OVERRIDE, set in amiga-68020.cmake): drop the
# -fPIC / -fPIE flags GNU.cmake adds, which m68k-amigaos-as cannot assemble (I1503A).
foreach(lang C CXX ASM)
  set(CMAKE_${lang}_COMPILE_OPTIONS_PIC "")
  set(CMAKE_${lang}_COMPILE_OPTIONS_PIE "")
endforeach()
