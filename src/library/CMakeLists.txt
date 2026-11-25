# Local file browse (plan M1.1 phase 4). The directory iterator is the only
# OS-specific part and lives under src/core/<os>/ (rule 3); macOS and Linux
# share the POSIX file.
if(SEL_AMIGA)
  set(SEL_DIR_SOURCE ${PROJECT_SOURCE_DIR}/src/core/amiga/dir.c)
  set(SEL_NET_SOURCE ${PROJECT_SOURCE_DIR}/src/core/amiga/net.c)
  set(SEL_WATCH_SOURCE ${PROJECT_SOURCE_DIR}/src/core/amiga/watch.c)
else()
  if(APPLE)
    set(SEL_WATCH_SOURCE ${PROJECT_SOURCE_DIR}/src/core/macos/watch.c)
  elseif(EMSCRIPTEN) # I694a: no inotify in the browser
    set(SEL_WATCH_SOURCE ${PROJECT_SOURCE_DIR}/src/core/web/watch.c)
  else()
    set(SEL_WATCH_SOURCE ${PROJECT_SOURCE_DIR}/src/core/linux/watch.c)
  endif()
  set(SEL_NET_SOURCE ${PROJECT_SOURCE_DIR}/src/core/posix/net.c)
  set(SEL_DIR_SOURCE ${PROJECT_SOURCE_DIR}/src/core/macos/dir.c)
  # dir.c uses PATH_MAX and st_mtim. CMAKE_C_STANDARD 99 compiles with -std=c99, which makes glibc hide both (I990b);
  # _DEFAULT_SOURCE restores them on glibc and is ignored on macOS.
  # net.c uses getaddrinfo, struct addrinfo and clock_gettime(CLOCK_MONOTONIC), hidden by -std=c99 on glibc the same way (I1131 CI).
  set_source_files_properties(${SEL_DIR_SOURCE} ${SEL_NET_SOURCE} PROPERTIES COMPILE_DEFINITIONS _DEFAULT_SOURCE)
endif()
# Playlist codecs (plan M1.2 phase 3): portable C, no OS code.
add_library(selecta_library STATIC local.c ${SEL_DIR_SOURCE}
  playlist/playlist.c playlist/formats/hippo.c playlist/formats/m3u.c playlist/formats/pls.c playlist/formats/xspf.c export/wav.c export/svx.c)
target_include_directories(selecta_library PUBLIC ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR})

# Library database and worker (plan 2026-10-25-m3-library.md Phase 1, D-M3-1/D-M3-2): vendored
# SQLite, schema v1 with migrations, the memsys5 heap and the worker with its SPSC queues. The
# Amiga build runs requests on the caller's task until the library subtask (Phase 12).
add_subdirectory(${PROJECT_SOURCE_DIR}/third_party/sqlite ${CMAKE_BINARY_DIR}/third_party/sqlite)
target_sources(selecta_library PRIVATE db/amiga_vfs.c db/appdir.c db/db.c db/index.c db/schema.c db/worker.c db/search.c db/search_cache.c db/scan.c db/user.c db/folders.c db/fetch.c db/rating_push.c db/pin.c db/vote_push.c db/lyrics_fetch.c db/job.c db/genre.c db/art.c db/songdb.c db/srcmirror.c db/items.c db/similar.c db/duplicates.c db/art_scrape.c db/deepsid_info.c db/deepsid_list.c db/testgen.c db/test_slow.c vgm_chips.c devilbox_loudness.c devilbox_lyrics.c stream_open.c record_name.c songlen.c uadedata.c meta_utf8.c radio.c composer.c uadedb.c siinfo_lines.c xxh32.c lyrics.c query.c regex.c share.c)
target_include_directories(selecta_library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/db)
# The test knobs and stream_open.c call usleep and popen, net/backoff.c calls nanosleep with struct timespec, and net/devilbox.c calls fchmod; -std=c99 hides all of them on glibc (I990b, I787 items.c, I1130b, CI run 42250330619 backoff.c, CI run 42254434695 devilbox.c); _DEFAULT_SOURCE restores them, ignored on macOS.
set_source_files_properties(db/test_slow.c db/items.c stream_open.c net/backoff.c net/devilbox.c sources/sync_net.c PROPERTIES COMPILE_DEFINITIONS _DEFAULT_SOURCE)
target_link_libraries(selecta_library PUBLIC selecta_sqlite selecta_platform) # I691c2: the platform family table lives in selecta_platform, never in the GUI
if(SEL_AMIGA)
  target_compile_definitions(selecta_library PRIVATE SEL_LIBRARY_NO_THREAD)
endif()

# Network (plan 2026-10-25-m3-library.md Phase 3, D-M3-4): the socket table with the guard and host
# map (one file per OS under src/core/) and the HTTP/1.1 client on top of it.
target_sources(selecta_library PRIVATE ${SEL_NET_SOURCE} net/netpolicy.c net/http.c net/tls_gate.c net/ftp.c net/mirrors.c net/backoff.c net/devilbox.c net/pi_helper.c md5.c entropy.c support.c cache.c zip_member.c sysfile.c sysfile_fetch.c)
# I1470: the saved DEViLBOX login in the Mac Keychain behind Touch ID; every other platform keeps the 0600 token file.
if(APPLE)
  enable_language(OBJC)
  target_sources(selecta_library PRIVATE net/keystore_macos.m)
  target_compile_options(selecta_library PRIVATE $<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>)
  target_link_libraries(selecta_library PUBLIC "-framework Foundation" "-framework Security" "-framework LocalAuthentication")
else()
  target_sources(selecta_library PRIVATE net/keystore_none.c)
endif()
if(SEL_AMIGA)
  # I899g: https through the user's AmiSSL v5, opened at runtime (tls_amissl.c); the SDK headers are fetched here.
  include(${PROJECT_SOURCE_DIR}/cmake/amissl_sdk.cmake)
  target_sources(selecta_library PRIVATE net/tls_amissl.c)
  target_compile_definitions(selecta_library PRIVATE SEL_TLS_AMISSL)
  set_source_files_properties(net/tls_amissl.c PROPERTIES INCLUDE_DIRECTORIES "${AMISSL_SDK}/include"
                              COMPILE_OPTIONS "-Wno-pedantic") # the SDK inline stubs use GNU statement expressions
  # I623: a Ctrl-C swallowed by a bsdsocket wait must survive the net layer (rig-i623-net-break).
  add_executable(selecta-net-break ${PROJECT_SOURCE_DIR}/tests/amiga/net_break.c)
  target_link_libraries(selecta-net-break PRIVATE selecta_library)
else()
  target_sources(selecta_library PRIVATE net/tls.c)
  add_subdirectory(${PROJECT_SOURCE_DIR}/third_party/mbedtls ${CMAKE_BINARY_DIR}/third_party/mbedtls)
  target_link_libraries(selecta_library PUBLIC selecta_mbedtls)
endif()

# Sources (plan Phase 4, I157, I158): the sel_source interface and registry, song keys, the Modland
# format table and the local source (scan over sel_browse).
# I819: the format table and its one display label (sel_format_label) are their own small library so the UI model links them
# without the database.
add_library(selecta_formats STATIC formats_table.c)
target_include_directories(selecta_formats PUBLIC ${PROJECT_SOURCE_DIR}/include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(selecta_library PUBLIC selecta_formats)
target_sources(selecta_library PRIVATE source.c sources/local.c sources/modland.c sources/modland_sync.c sources/modland_net.c sources/sync_net.c sources/sync_services.c sources/hippo.c sources/hippo_net.c sources/hippo_sync.c sources/hippo_prg.c sources/hippo_publish.c ${SEL_WATCH_SOURCE})
if(APPLE)
  target_link_libraries(selecta_library PUBLIC "-framework CoreServices")
endif()

# Archive adapters (I159, D-M3-7): vendored miniz (zip) and lhasa (lha/lzh), memory in, memory out.
add_library(selecta_archive STATIC
  ${PROJECT_SOURCE_DIR}/third_party/miniz/miniz.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/crc16.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/ext_header.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lh1_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lh5_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lh6_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lh7_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_arch_unix.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_basic_reader.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_endian.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_file_header.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_input_stream.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lha_reader.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lhx_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lk7_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lz5_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/lzs_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/macbinary.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/null_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/pm1_decoder.c
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/pm2_decoder.c)
target_include_directories(selecta_archive PUBLIC ${PROJECT_SOURCE_DIR}/third_party/miniz
  ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib/public PRIVATE ${PROJECT_SOURCE_DIR}/third_party/lhasa/lib)
# Third-party source: no project warning flags. miniz without stdio and time (memory in, memory out).
target_compile_options(selecta_archive PRIVATE -w)
target_compile_definitions(selecta_archive PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
# lhasa calls strdup (lha_file_header.c). CMAKE_C_STANDARD 99 compiles with -std=c99, which makes glibc hide the POSIX
# declarations, and gcc 14 (ubuntu-latest) turns the implicit declaration into an error (I988). _DEFAULT_SOURCE restores
# the POSIX 2008 set on glibc and is ignored on macOS and libnix.
target_compile_definitions(selecta_archive PRIVATE _DEFAULT_SOURCE)
target_link_libraries(selecta_library PUBLIC selecta_archive selecta_shared_archive selecta_shared_source)

# Song length database (I605, feature F1): tools/songlen_bake.c turns the audacious-uade-tools songlengths.tsv into the
# sorted binary file the engine reads by seeks (songlen.h). The TSV is not in the repo: pass its path as
# -DSELECTA_SONGLENGTHS_TSV=<.../tsv/pretty/xxh32/songlengths.tsv>; without it (or on the Amiga cross build, which
# only installs the file) no file is made and every lookup finds nothing. The result is <build>/songlengths.bin,
# to be installed as <config dir>/songlengths.bin.
if(NOT SEL_AMIGA)
  add_library(selecta_songlen_bake STATIC songlen_bake.c uadedb_bake.c)
  target_include_directories(selecta_songlen_bake PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  add_executable(songlen_bake ${PROJECT_SOURCE_DIR}/tools/songlen_bake.c)
  target_link_libraries(songlen_bake PRIVATE selecta_songlen_bake)
  add_executable(uadedb_bake ${PROJECT_SOURCE_DIR}/tools/songlen_bake.c) # I774k: same source, directory form
  target_link_libraries(uadedb_bake PRIVATE selecta_songlen_bake)
  set(SELECTA_SONGLENGTHS_TSV "" CACHE FILEPATH "audacious-uade-tools songlengths.tsv (xxh32 pretty form) to bake into songlengths.bin")
  if(SELECTA_SONGLENGTHS_TSV AND EXISTS "${SELECTA_SONGLENGTHS_TSV}")
    add_custom_command(
      OUTPUT ${CMAKE_BINARY_DIR}/songlengths.bin
      COMMAND songlen_bake "${SELECTA_SONGLENGTHS_TSV}" ${CMAKE_BINARY_DIR}/songlengths.bin
      DEPENDS songlen_bake "${SELECTA_SONGLENGTHS_TSV}"
      COMMENT "Baking the song length database")
    add_custom_target(songlengths ALL DEPENDS ${CMAKE_BINARY_DIR}/songlengths.bin)
  else()
    message(STATUS "Song length database skipped: pass -DSELECTA_SONGLENGTHS_TSV=<songlengths.tsv> to bake songlengths.bin")
  endif()
  # I774o R12: with -DSELECTA_UADE_TOOLS_DIR=<audacious-uade-tools checkout> the uadedata target bakes the whole UADE data set
  # (songlengths, uadeinfo, uademd5, uadecredits, uadeprov) into <build>/uadedata/, ready to bundle or serve; the in-app
  # downloader (uadedata.c) only updates these files.
  set(SELECTA_UADE_TOOLS_DIR "" CACHE PATH "audacious-uade-tools checkout to bake the UADE data set from")
  if(SELECTA_UADE_TOOLS_DIR AND IS_DIRECTORY "${SELECTA_UADE_TOOLS_DIR}")
    add_custom_command(
      OUTPUT ${CMAKE_BINARY_DIR}/uadedata/uadeinfo.bin
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/uadedata
      COMMAND uadedb_bake "${SELECTA_UADE_TOOLS_DIR}" ${CMAKE_BINARY_DIR}/uadedata
      DEPENDS uadedb_bake
      COMMENT "Baking the UADE data set")
    add_custom_target(uadedata ALL DEPENDS ${CMAKE_BINARY_DIR}/uadedata/uadeinfo.bin)
  endif()
endif()

# Prebuilt empty library database (I625a8e): a cold first start ran the 65 DDL statements of SCHEMA_FINAL, 3336 ms on a 68020
# (I625a8d). tools/library_template_bake.c runs the same sel_schema_migrate at build time and writes <build>/library-template.db;
# sel_library_open copies it next to the new library.db (SEL_LIBTEMPLATE_NAME, db.h) and falls back to the DDL when it is
# missing. Install it in the same directory as library.db (the config dir), like songlengths.bin. A SQLite file is platform
# independent. The Amiga cross build cannot run a tool it builds, so it takes the host-built one:
# -DSELECTA_TEMPLATEBAKE_EXE=<path to the host library_template_bake>; without it no file is made and the DDL path stays.
if(NOT SEL_AMIGA AND NOT EMSCRIPTEN) # I694a: the browser build takes the DDL path
  add_executable(library_template_bake ${PROJECT_SOURCE_DIR}/tools/library_template_bake.c)
  target_link_libraries(library_template_bake PRIVATE selecta_library selecta_core)
  set(LIBTEMPLATE_CMD library_template_bake)
  set(LIBTEMPLATE_DEP library_template_bake)
elseif(SELECTA_TEMPLATEBAKE_EXE)
  set(LIBTEMPLATE_CMD "${SELECTA_TEMPLATEBAKE_EXE}")
  set(LIBTEMPLATE_DEP "${SELECTA_TEMPLATEBAKE_EXE}")
endif()
if(LIBTEMPLATE_CMD)
  add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/library-template.db
    COMMAND ${LIBTEMPLATE_CMD} ${CMAKE_BINARY_DIR}/library-template.db
    DEPENDS ${LIBTEMPLATE_DEP} ${CMAKE_CURRENT_SOURCE_DIR}/db/schema.c ${CMAKE_CURRENT_SOURCE_DIR}/db/schema.h
    COMMENT "Baking the library template database")
  add_custom_target(library_template ALL DEPENDS ${CMAKE_BINARY_DIR}/library-template.db)
else()
  message(STATUS "Library template database skipped: pass -DSELECTA_TEMPLATEBAKE_EXE=<host library_template_bake> on the Amiga build")
endif()
target_sources(selecta_library PRIVATE sid_chips.c) # I1521a-HVSCCHIP
