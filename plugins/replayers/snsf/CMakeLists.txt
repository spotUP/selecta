# SNSF replayer (I705a, bbmp backend bsnes): Super Famicom sound sets (.snsf, .minisnsf with .snsflib) through the vendored
# bsnes core (third_party/bsnes, GPL-3.0, C++17 plus libco) and psflib (third_party/psflib, MIT) behind a RENDER adapter.
# GPL, so it only ever builds as a loadable module, and only when SELECTA_GPL_PLUGINS=ON; the core binaries never link it.
# Amiga (I1503A): LoadSeg module Players/sel_snsf (sel_seg_snsf) holding adapter.c, the bsnes core and libstdc++; the registry
# links only probe.c as the manifest. libco gets an m68k backend (third_party/bsnes/libco/m68k.c), nall's POSIX headers come from
# amiga_posix (declarations only), zlib from the vendored miniz through amiga_zlib. Real-time speed on 68k is unmeasured.
# Picture processor: the sfc/ppu unit holds the PPU wrapper plus the accurate PPU in one translation unit and is built
# whole; the wrapper runs the fast PPU (configuration Hacks/PPU/Fast, set by the bridge), whose unit sfc/ppu-fast is built too.
set(BSNES_DIR "${PROJECT_SOURCE_DIR}/third_party/bsnes")
set(PSFLIB_DIR "${PROJECT_SOURCE_DIR}/third_party/psflib")
# -fPIC ICEs m68k gcc 6.5 and a LoadSeg module needs none; same switch as SEL_PIC on branch i1503a-t1c (a9c05141), local until it lands.
if(SEL_AMIGA)
  set(SNSF_PIC OFF)
else()
  set(SNSF_PIC ON)
endif()
if(NOT SEL_AMIGA)
  find_package(ZLIB REQUIRED)
endif()
enable_language(CXX)

set(BSNES_SFC_SOURCES
  sfc/interface/interface.cpp sfc/system/system.cpp sfc/controller/controller.cpp sfc/cartridge/cartridge.cpp
  sfc/memory/memory.cpp sfc/cpu/cpu.cpp sfc/smp/smp.cpp sfc/dsp/dsp.cpp sfc/ppu/ppu.cpp sfc/ppu-fast/ppu.cpp
  sfc/expansion/expansion.cpp sfc/coprocessor/coprocessor.cpp sfc/slot/slot.cpp emulator/emulator.cpp
  processor/wdc65816/wdc65816.cpp processor/spc700/spc700.cpp processor/arm7tdmi/arm7tdmi.cpp)
list(TRANSFORM BSNES_SFC_SOURCES PREPEND "${BSNES_DIR}/bsnes/")

add_library(selecta_bsnes_core STATIC ${BSNES_SFC_SOURCES} "${BSNES_DIR}/libco/libco.c" bsnes_bridge.cpp
  "${PSFLIB_DIR}/psflib.c")
# Plain -I, not SYSTEM: m68k-amigaos gcc wraps -isystem headers in an implicit extern "C", which breaks nall's C++ (AMIGA3-SNSF);
# warnings stay quiet through -w below. PRIVATE: adapter.c gets psflib through THIRD_PARTY_INCLUDES and needs no bsnes header.
target_include_directories(selecta_bsnes_core PRIVATE "${BSNES_DIR}/bsnes" "${BSNES_DIR}" "${PSFLIB_DIR}")
target_include_directories(selecta_bsnes_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(selecta_bsnes_core PRIVATE -w -fvisibility=hidden)
if(SEL_AMIGA)
  target_include_directories(selecta_bsnes_core BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/amiga_zlib" "${PROJECT_SOURCE_DIR}/third_party/miniz")
  target_include_directories(selecta_bsnes_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/amiga_posix")
  # nall uses typeid (any.hpp) and throw (vector); the Amiga toolchain defaults to -fno-rtti -fno-exceptions.
  target_compile_options(selecta_bsnes_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-frtti -fexceptions>)
  target_link_libraries(selecta_bsnes_core PUBLIC selecta_archive)
  target_sources(selecta_bsnes_core PRIVATE amiga_math.c)
else()
  target_link_libraries(selecta_bsnes_core PUBLIC ZLIB::ZLIB)
endif()
set_target_properties(selecta_bsnes_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS ON
  C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ${SNSF_PIC})

set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
if(SEL_AMIGA)
  # I1503A: an on-demand LoadSeg module Players/sel_snsf; libstdc++ (operator new/delete) is named for the C driver link.
  sel_add_plugin(snsf 1 adapter.c probe.c MANIFEST probe.c THIRD_PARTY_INCLUDES "${PSFLIB_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(sel_seg_snsf PRIVATE selecta_bsnes_core stdc++ m)
else()
  sel_add_plugin(snsf 1 MODULE adapter.c probe.c THIRD_PARTY_INCLUDES "${PSFLIB_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(sel_module_snsf PRIVATE selecta_bsnes_core)
endif()
