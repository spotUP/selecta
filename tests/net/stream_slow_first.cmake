# MAC-RKO-PLAYFAIL: a song host that takes longer than 3 s to send the first byte of a cold file (remix.kwed.org
# measured 2.7-3.2 s) must still open. Song and stream requests used the HTTP client's 3 s first-byte default, so
# OPEN failed with first_byte_timeout and a retry (file now warm) played. The fixture route /slow_song.mod waits 5 s
# before the first byte. Covers the whole-file read (OPEN + @render) and the live stream thread (@stream_live).
# -DCLI=<selecta-cli> -DWORK=<fixture work dir>
file(READ "${WORK}/port" port)
string(STRIP "${port}" port)
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "fixture.test=http://127.0.0.1:${port}")
file(WRITE "${WORK}/slowfirst-read.sel" "OPEN http://fixture.test/slow_song.mod\nPLAY\n@render 4410\n@stream_stats\n")
file(WRITE "${WORK}/slowfirst-live.sel" "OPEN http://fixture.test/slow_song.mod\n@stream_live\n")
foreach(kind read live)
  execute_process(COMMAND "${CLI}" script "${WORK}/slowfirst-${kind}.sel" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc
    TIMEOUT 30)
  set(all "${o}${e}")
  if(all MATCHES "ERROR open_failed" OR all MATCHES "first_byte_timeout")
    message(FATAL_ERROR "MAC-RKO-PLAYFAIL: ${kind} open of a 5 s first-byte song failed\n${all}")
  endif()
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "MAC-RKO-PLAYFAIL: ${kind} script exited ${rc}\n${all}")
  endif()
endforeach()
message(STATUS "stream_slow_first_ok")
