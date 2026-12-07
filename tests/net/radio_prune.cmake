# RADIO-DBLCLICK-8C4F: a complete Radio Browser sync removes stations the directory no longer lists; a failed sync removes
# nothing; a liked or playlisted station that was removed stays listed as Offline and links back when the directory lists it again.
#  1. sync with the extra station Zeta-FM listed (fixture file <port>.rb_extra): 4 station rows;
#  2. Zeta-FM gets 5 stars and a playlist entry (sqlite);
#  3. a sync against a dead directory fails: Zeta-FM's row stays;
#  4. the directory stops listing Zeta-FM, a complete sync removes its row; the rating and playlist entry stay, and
#     Top Rated and the playlist list it named Zeta-FM, artist Offline;
#  5. the directory lists Zeta-FM again: its row is back and Top Rated shows it without Offline.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DMP3=<sine.mp3> -DICY=<icy_server.py> -DSQLITE3=<sqlite shell> -DDUMP=<collection_dump>
set(PORT "${WORK}/rbp-port")
set(DB "${WORK}/rbp.db")
set(ZETA "radiobrowser:zzzz-9999/Zeta-FM")
file(REMOVE_RECURSE "${PORT}" "${PORT}.requests" "${PORT}.rb_extra" "${DB}" "${WORK}/rbp-cache")
file(WRITE "${PORT}.rb_extra" "1")
execute_process(COMMAND sh -c "python3 -I '${ICY}' '${PORT}' '${MP3}' 40 >/dev/null 2>&1 &")
foreach(i RANGE 50)
  if(EXISTS "${PORT}")
    file(READ "${PORT}" sp)
    if(NOT sp STREQUAL "")
      break()
    endif()
  endif()
  execute_process(COMMAND sleep 0.1)
endforeach()
string(STRIP "${sp}" sp)
if(sp STREQUAL "")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: fixture server did not start")
endif()
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "icy.test=http://127.0.0.1:${sp},rb.test=http://127.0.0.1:${sp},dead.test=http://127.0.0.1:1")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/rbp-cache")
set(ENV{SELECTA_RADIO_BROWSER} "http://rb.test")

function(rows out)
  execute_process(COMMAND "${SQLITE3}" "${DB}" "SELECT count(*) FROM songs WHERE key LIKE 'radiobrowser:%';SELECT count(*) FROM songs WHERE key='${ZETA}';SELECT count(*) FROM ratings WHERE key='${ZETA}';SELECT count(*) FROM playlist_entries WHERE key='${ZETA}';"
    OUTPUT_VARIABLE o RESULT_VARIABLE r)
  string(REPLACE "\n" " " o "${o}")
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

execute_process(COMMAND "${CLI}" library sync --db "${DB}" --now 1000 radiobrowser "http://rb.test"
  OUTPUT_VARIABLE so ERROR_VARIABLE se RESULT_VARIABLE src TIMEOUT 30)
rows(r)
if(NOT src EQUAL 0 OR NOT r STREQUAL "4 1 0 0")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: first sync wants 4 stations with Zeta-FM, got '${r}' (rc=${src})\n${so}${se}")
endif()
execute_process(COMMAND "${SQLITE3}" "${DB}" "INSERT INTO ratings(key,rating) VALUES('${ZETA}',5);INSERT INTO playlists(id,name) VALUES(77,'Prune test');INSERT INTO playlist_entries(playlist_id,pos,key) VALUES(77,0,'${ZETA}');"
  RESULT_VARIABLE qr)

set(ENV{SELECTA_RADIO_BROWSER} "http://dead.test")
file(REMOVE "${PORT}.rb_extra")
execute_process(COMMAND "${CLI}" library sync --db "${DB}" --now 2000 radiobrowser "http://dead.test"
  OUTPUT_VARIABLE fo ERROR_VARIABLE fe RESULT_VARIABLE frc TIMEOUT 30)
rows(r)
if(NOT r STREQUAL "4 1 1 1")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: a failed sync removed rows, got '${r}' (rc=${frc})\n${fo}${fe}")
endif()

set(ENV{SELECTA_RADIO_BROWSER} "http://rb.test")
execute_process(COMMAND "${CLI}" library sync --db "${DB}" --now 3000 radiobrowser "http://rb.test"
  OUTPUT_VARIABLE so ERROR_VARIABLE se RESULT_VARIABLE src TIMEOUT 30)
rows(r)
if(NOT src EQUAL 0 OR NOT r STREQUAL "3 0 1 1")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: complete sync must remove Zeta-FM and keep its rating and entry, got '${r}' (rc=${src})\n${so}${se}")
endif()
execute_process(COMMAND "${DUMP}" "${DB}" liked OUTPUT_VARIABLE lo RESULT_VARIABLE lrc)
execute_process(COMMAND "${DUMP}" "${DB}" playlist 77 OUTPUT_VARIABLE po RESULT_VARIABLE prc)
if(NOT lo MATCHES "row=radiobrowser:zzzz-9999/Zeta-FM\\|Zeta-FM\\|Offline" OR NOT po MATCHES "row=radiobrowser:zzzz-9999/Zeta-FM\\|Zeta-FM\\|Offline")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: the removed station is not listed Offline\nliked:\n${lo}\nplaylist:\n${po}")
endif()

file(WRITE "${PORT}.rb_extra" "1")
execute_process(COMMAND "${CLI}" library sync --db "${DB}" --now 4000 radiobrowser "http://rb.test"
  OUTPUT_VARIABLE so ERROR_VARIABLE se RESULT_VARIABLE src TIMEOUT 30)
rows(r)
execute_process(COMMAND "${DUMP}" "${DB}" liked OUTPUT_VARIABLE lo)
if(NOT src EQUAL 0 OR NOT r STREQUAL "4 1 1 1" OR NOT lo MATCHES "row=radiobrowser:zzzz-9999/Zeta-FM\\|Zeta-FM\\|" OR lo MATCHES "Offline")
  message(FATAL_ERROR "RADIO-DBLCLICK-8C4F: Zeta-FM did not link back, got '${r}'\n${lo}${so}${se}")
endif()
message(STATUS "radio_prune_ok")
