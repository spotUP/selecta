# Internal helper library shared by several plugins (RULES.md rule 3, I228). Not public SDK: only the plugins link it,
# and cmake/sel_check_includes.cmake whitelists this directory next to include/selecta. Include root is plugins/shared,
# so a plugin writes #include "paula/paula_voices.h" or #include "stream/stream_pcm.h".
#   paula/   Paula register bus and voice sink (paula, paula_shadow, paula14 outputs; integer only, runs in the audio task)
#   viz/     header-only pixel helpers and descriptor of the viz plugins (sel_surface clear, rect, line)
#   stream/  header-only helpers of the stream decoders (ID3 tags, PCM resampling for minimp3 and stb_vorbis)
add_library(selecta_plugin_shared STATIC paula/paula_voices.c paula/paula_hw.c)
target_include_directories(selecta_plugin_shared PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_plugin_shared PRIVATE "${PROJECT_SOURCE_DIR}/include")

# I517 phase 2: the pure helpers the core sources and the source plugins (plugins/sources/<id>) both need. One copy
# each, linked by selecta_library and by every plugin that uses them.
#   source/   json_scan, url_path (incl. sel_url_unquote), latin1 (sel_latin1_to_utf8), sync_text.h (chomp, safe path)
#   archive/  zip / lha / lzx / pp20 adapters over the vendored miniz and lhasa (selecta_archive)
add_library(selecta_shared_source STATIC source/json_scan.c source/url_path.c source/latin1.c source/license_name.c source/xml_scan.c source/uhc.c source/uhc_parse.c source/uhc_remix.c source/uhc_sync.c)
target_include_directories(selecta_shared_source PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_source PRIVATE "${PROJECT_SOURCE_DIR}/include")
# I285p-P1: the yt-dlp runner of the yt-dlp sites (spawn, login, entry reader, playlist import, play pipe). Built for the Amiga too
# (I285i relay), where popen/pclose and the atomics are stubbed out (no child, no libatomic).
add_library(selecta_shared_ytdlp STATIC source/ytdlp.c)
target_include_directories(selecta_shared_ytdlp PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(selecta_shared_ytdlp PUBLIC selecta_shared_source)
# YOUTUBE SLOW START: the persistent resolver script ships inside the library as a byte array (no file to install or find at run
# time). Generated on every target; ytdlp.c includes it only off the Amiga.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/source/ytdlp_resolver.py ytr_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ytr_arr "${ytr_hex}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ytdlp_resolver_py.h "static const unsigned char k_resolver_py[] = {${ytr_arr} 0x00};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/source/ytdlp_resolver.py)
target_include_directories(selecta_shared_ytdlp PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_library(selecta_shared_curlsite STATIC source/curlsite.c)
target_include_directories(selecta_shared_curlsite PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(selecta_shared_curlsite PUBLIC selecta_shared_ytdlp)
add_library(selecta_shared_archive STATIC archive/archive.c archive/archive_lzx.c archive/archive_pp20.c)
target_include_directories(selecta_shared_archive PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_archive PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(selecta_shared_archive PUBLIC selecta_archive)

# I892c1: RAOP (AirPlay 1) sender, pure part: ALAC escape-frame packer, AES-128-CBC packet encrypt, RSA-OAEP key wrap, SDP
# ANNOUNCE builder. No sockets or OS calls. Crypto from third_party/mbedtls, which src/library/CMakeLists.txt adds off the
# Amiga (SEL_NO_TLS); on the Amiga it is added here, for the RAOP code only (I1004, I895 decides how the plugin ships it).
if(SEL_AMIGA AND NOT TARGET selecta_mbedtls)
  add_subdirectory(${PROJECT_SOURCE_DIR}/third_party/mbedtls ${CMAKE_BINARY_DIR}/third_party/mbedtls)
endif()
# Socket shims (RULES 4a): the POSIX backend on the host, the bsdsocket backend on the Amiga. The Amiga backends hold no
# socket code, they call src/core/amiga/net.c (one socket layer); selecta_library supplies it at link time.
if(SEL_AMIGA)
  set(SEL_RAOP_SOCK raop/raop_sock_amiga.c)
  set(SEL_UPNP_SOCK upnp/upnp_sock_amiga.c)
else()
  set(SEL_RAOP_SOCK raop/raop_sock_posix.c)
  set(SEL_UPNP_SOCK upnp/upnp_sock_posix.c)
endif()
if(TARGET selecta_mbedtls)
  add_library(selecta_shared_raop STATIC raop/raop.c)
  target_include_directories(selecta_shared_raop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(selecta_shared_raop PUBLIC selecta_mbedtls)
  # I892c2: RTSP session and RTP sender over the socket shim (raop_sock.h).
  add_library(selecta_shared_raop_net STATIC raop/raop_session.c ${SEL_RAOP_SOCK})
  target_include_directories(selecta_shared_raop_net PRIVATE "${PROJECT_SOURCE_DIR}/src/core/amiga")
  target_link_libraries(selecta_shared_raop_net PUBLIC selecta_shared_raop)
endif()

# I894a1: UPnP / DLNA media server discovery (SSDP + device description). All sockets go through upnp/upnp_sock.h. The
# HTTP fetch is src/library/net/http.c, so the user of this library links selecta_library as well.
add_library(selecta_shared_upnp STATIC upnp/upnp.c ${SEL_UPNP_SOCK})
target_include_directories(selecta_shared_upnp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_upnp PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src/library" "${PROJECT_SOURCE_DIR}/src/core/amiga")
target_link_libraries(selecta_shared_upnp PUBLIC selecta_shared_source)

# I892e1: Chromecast CASTV2. cast.c (framing, protobuf, status JSON) is pure and builds everywhere; cast_session.c rides the
# socket table (src/library/net/net.h) and tls.h, so the user links selecta_library as well. On the Amiga the TLS half
# answers SEL_CAST_E_TLS until I899 (sel_tls_open_insecure is the SEL_NO_TLS stub there).
add_library(selecta_shared_mdns STATIC mdns/mdns.c) # I892e1: mDNS browsing; cast discovery now, AirPlay _raop._tcp later
target_include_directories(selecta_shared_mdns PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_mdns PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src/library")
target_link_libraries(selecta_shared_mdns PUBLIC selecta_shared_upnp) # the UDP socket shim lives there (upnp_sock.h)

add_library(selecta_shared_cast STATIC cast/cast.c cast/cast_session.c cast/cast_discover.c cast/cast_http.c)
target_include_directories(selecta_shared_cast PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_cast PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src/library")
target_link_libraries(selecta_shared_cast PUBLIC selecta_shared_source selecta_shared_mdns)

# I1544b: jam party guest server (design 2026-12-05-i1543-jam-party.md sections 3, 8). Same socket layer as cast_http,
# single threaded; the guest page is embedded so the server needs no files at run time.
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/sel_jam_guest_page.c"
  COMMAND "${CMAKE_COMMAND}" "-DIN=${CMAKE_CURRENT_SOURCE_DIR}/jam/guest_page.html"
    "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/sel_jam_guest_page.c" "-DSYM=sel_jam_guest_page"
    -P "${PROJECT_SOURCE_DIR}/cmake/embed_blob.cmake"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/jam/guest_page.html" "${PROJECT_SOURCE_DIR}/cmake/embed_blob.cmake"
  COMMENT "Embedding jam guest page")
# I1544d: nayuki QR Code generator (MIT, third_party/qrcodegen), one copy for the jam glue and every UI's Jam panel.
# I1544g: jam/jam_qr.c is the one encode call (sel_jam_qr) the desktop and the text UI (Amiga module too) share.
add_library(selecta_qrcodegen STATIC "${PROJECT_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.c" jam/jam_qr.c)
target_include_directories(selecta_qrcodegen PUBLIC "${PROJECT_SOURCE_DIR}/third_party/qrcodegen" "${CMAKE_CURRENT_SOURCE_DIR}/jam")
# I1543b: jam_follow.c is the Synced Jam pusher and follower over selecta_shared_remote (design section 6).
add_library(selecta_shared_jam STATIC jam/jam_http.c jam/jam_host.c jam/jam_follow.c "${CMAKE_CURRENT_BINARY_DIR}/sel_jam_guest_page.c")
target_include_directories(selecta_shared_jam PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/src/engine"
  "${PROJECT_SOURCE_DIR}/src/library")
target_include_directories(selecta_shared_jam PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(selecta_shared_jam PUBLIC selecta_shared_remote selecta_core selecta_library PRIVATE selecta_qrcodegen)
# I1543a: remote protocol over TCP (AUTH, IDLE; design 2026-12-05-i1543-jam-party.md sections 6, 8). Same socket layer as
# cast_http, single threaded, polled by the host on the engine thread; built on every target so the Amiga gets it.
add_library(selecta_shared_remote STATIC remote/remote_proto.c)
target_include_directories(selecta_shared_remote PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(selecta_shared_remote PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src/library")
target_link_libraries(selecta_shared_remote PUBLIC selecta_core selecta_library)

# I1390d2: live HLS playlist + segment ring for the AirPlay video stream (served by cast_http entries mode). Pure C and
# built on every target: the Amiga TV measure (I1390b design 2.2) serves the same live HLS.
add_library(selecta_shared_hls STATIC hls/hls_live.c)
target_include_directories(selecta_shared_hls PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

# I685b/I685c: MUI custom class package; sel_mcc_static on every target, the .mcc spike targets inside it on the Amiga only.
add_subdirectory(mcc)
