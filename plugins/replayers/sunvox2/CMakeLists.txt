# SunVox 2.x replayer, Amiga only (I1503A-TP-sunvox): .sunvox songs newer than the 2009 engine of plugins/replayers/sunvox,
# through the SunVox Library 2.1.4d engine built from source (third_party/sunvox2, MIT + "Powered by SunVox" credit, see
# CREDITS.txt). On-demand LoadSeg module Players/sel_sunvox2 (the sunvox/hively pattern): adapter.c plus the C++ engine plus
# libstdc++; the registry links only probe.c as the manifest. Soft-float objects (no -m68881), SEL_RP_NEEDS_FLOAT.
# Syntax-checked with m68k-amigaos-g++ GCC 16 (~/opt/amiga16); NOT built or linked yet.
enable_language(CXX)
set(SV2_DIR "${PROJECT_SOURCE_DIR}/third_party/sunvox2")
file(GLOB_RECURSE SV2_SOURCES "${SV2_DIR}/lib_sunvox/*.cpp" "${SV2_DIR}/lib_dsp/*.cpp")
list(APPEND SV2_SOURCES
  "${SV2_DIR}/sunvox_lib/main/sunvox_lib.cpp"
  "${SV2_DIR}/lib_sundog/file/file.cpp" "${SV2_DIR}/lib_sundog/file/file_format.cpp"
  "${SV2_DIR}/lib_sundog/file/file_format_rw.cpp" "${SV2_DIR}/lib_sundog/log/log.cpp"
  "${SV2_DIR}/lib_sundog/main/main.cpp" "${SV2_DIR}/lib_sundog/memory/memory.cpp"
  "${SV2_DIR}/lib_sundog/misc/misc.cpp" "${SV2_DIR}/lib_sundog/sound/sound.cpp"
  "${SV2_DIR}/lib_sundog/thread/thread.cpp" "${SV2_DIR}/lib_sundog/time/time.cpp")
# Tremor (integer Ogg Vorbis decoder, BSD, the copy SunVox ships in lib_vorbis/tremor) for the Vorbis Player module; the
# file list is TREMOR_SRC of upstream vorbis_makefile.inc. Big-endian m68k: <sys/types.h> sets BYTE_ORDER=BIG_ENDIAN.
foreach(f bitwise codebook dsp floor0 floor1 floor_lookup framing info mapping0 mdct misc res012 vorbisfile)
  list(APPEND SV2_SOURCES "${SV2_DIR}/lib_vorbis/tremor/${f}.c")
endforeach()
add_library(sunvox2_engine STATIC ${SV2_SOURCES})
target_include_directories(sunvox2_engine PRIVATE "${SV2_DIR}/lib_sundog" "${SV2_DIR}/lib_sunvox" "${SV2_DIR}/lib_dsp"
  "${SV2_DIR}/sunvox_lib/headers" "${SV2_DIR}/lib_vorbis/tremor")
target_compile_definitions(sunvox2_engine PRIVATE NOMAIN NOGUI NDEBUG MIN_SAMPLE_RATE=22050 SUNVOX_LIB NOVIDEO NOVCAP
  NOLIST NOFILEUTILS NOIMAGEFORMATS NOMIDI NOSOUND NOFLAC NOOGG NOMP3 COLOR16BITS PS_STYPE_FLOAT32 STYPE=PS_STYPE_FLOAT32)
# -fpermissive: the engine mixes uint and uint32_t pointers (both 32 bit here); no -fPIC on the Amiga (static link).
target_compile_options(sunvox2_engine PRIVATE -w -fpermissive -fno-exceptions -fno-rtti)
set_target_properties(sunvox2_engine PROPERTIES CXX_STANDARD 17)
# Tremor info.c calls alloca without <alloca.h>; libnix has no alloca function, so map it to the builtin.
target_compile_definitions(sunvox2_engine PRIVATE $<$<COMPILE_LANGUAGE:C>:alloca=__builtin_alloca>)
# sunvox_lib.cpp gives the sv_* API C linkage only on Windows/Apple/Linux/Emscripten (SUNVOX_EXPORT); adapter.c calls it from C.
set_source_files_properties("${SV2_DIR}/sunvox_lib/main/sunvox_lib.cpp" PROPERTIES COMPILE_DEFINITIONS "SUNVOX_EXPORT=extern \"C\"")

# amiga_stubs.cpp: single-thread pthread/semaphore stand-ins, __atomic_*_4, select and snet/svideo init (see its header).
sel_add_plugin(sunvox2 1 adapter.c probe.c amiga_stubs.cpp AMIGA_MANIFEST probe.c)
target_link_libraries(sel_seg_sunvox2 PRIVATE sunvox2_engine stdc++ m)
