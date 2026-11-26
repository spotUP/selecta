# QSF replayer (I704, bbmp backend Highly Quixotic): Capcom QSound songs (.qsf, .miniqsf with .qsflib) through the Highly
# Quixotic core (third_party/highly_quixotic, GPL-3.0, plain C) and psflib (third_party/psflib, MIT) behind a RENDER
# adapter. GPL, so it only ever builds as a loadable module, and only when SELECTA_GPL_PLUGINS=ON; the core binaries never
# link it. Amiga (I1503A): LoadSeg module Players/sel_qsf; zlib comes from the vendored miniz through amiga_zlib/zlib.h.
set(HQ_DIR "${PROJECT_SOURCE_DIR}/third_party/highly_quixotic")
set(PSFLIB_DIR "${PROJECT_SOURCE_DIR}/third_party/psflib")
if(NOT SEL_AMIGA)
  find_package(ZLIB REQUIRED)
endif()

add_library(selecta_qsf_core STATIC
  "${HQ_DIR}/kabuki.c" "${HQ_DIR}/qmix.c" "${HQ_DIR}/qsound.c" "${HQ_DIR}/qsound_ctr.c" "${HQ_DIR}/z80.c"
  "${PSFLIB_DIR}/psflib.c")
target_include_directories(selecta_qsf_core SYSTEM PUBLIC "${HQ_DIR}" "${PSFLIB_DIR}")
target_compile_definitions(selecta_qsf_core PRIVATE EMU_COMPILE HAVE_STDINT_H)
if(SEL_AMIGA)
  # m68k is big endian; the core's byte-order switch (emuconfig.h, qsound.c) needs the matching define.
  target_compile_definitions(selecta_qsf_core PRIVATE EMU_BIG_ENDIAN)
  target_include_directories(selecta_qsf_core BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/amiga_zlib" "${PROJECT_SOURCE_DIR}/third_party/miniz")
  target_link_libraries(selecta_qsf_core PUBLIC selecta_archive)
else()
  target_compile_definitions(selecta_qsf_core PRIVATE EMU_LITTLE_ENDIAN)
  target_link_libraries(selecta_qsf_core PUBLIC ZLIB::ZLIB)
endif()
target_compile_options(selecta_qsf_core PRIVATE -w -fvisibility=hidden -fgnu89-inline)
set_target_properties(selecta_qsf_core PROPERTIES C_STANDARD 11 C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ${SEL_PIC})

set(SEL_MODULE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/modules")
if(SEL_AMIGA)
  # I1503A: an on-demand LoadSeg module Players/sel_qsf; the registry links only probe.c as the manifest.
  sel_add_plugin(qsf 1 adapter.c probe.c AMIGA_MANIFEST probe.c THIRD_PARTY_INCLUDES "${HQ_DIR}" "${PSFLIB_DIR}")
  target_link_libraries(sel_seg_qsf PRIVATE selecta_qsf_core m)
else()
  sel_add_plugin(qsf 1 MODULE adapter.c probe.c THIRD_PARTY_INCLUDES "${HQ_DIR}" "${PSFLIB_DIR}")
  target_link_libraries(sel_module_qsf PRIVATE selecta_qsf_core)
endif()
