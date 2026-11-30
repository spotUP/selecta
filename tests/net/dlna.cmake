# I894a3: the dlna source, driven through selecta-cli against the UPnP fixture (tests/net/upnp_server.py).
#  1. sync of the device description URL: the tree is walked recursively through paged Browse: container "1" has
#     150 items over 2 pages plus a sub-container with 3 items, so listing_rows=153 and db_songs=153 (container "2"
#     is empty);
#  2. sync "discover" (unicast SSDP to the fixture through SELECTA_DLNA_SSDP): the same 153 rows, one M-SEARCH;
#  2c. I894a5 delta sync (see below);
#  3. OPEN + PLAY one song from the sub-container streams its res URL: the fixture saw the media GET, the stream went
#     through the source and sel_live, and the render holds non-zero samples (the played-samples sentinel).
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DMP3=<tests/m3/stream/sine.mp3> -DSRV=<upnp_server.py>
set(PORT "${WORK}/dlna-port")
set(DB "${WORK}/dlna.db")
set(DB2 "${WORK}/dlna2.db")
file(REMOVE_RECURSE "${PORT}" "${PORT}.requests" "${DB}" "${DB2}" "${WORK}/dlna.raw")
execute_process(COMMAND sh -c "python3 -I '${SRV}' '${PORT}' 180 '${MP3}' >/dev/null 2>&1 &")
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
if(NOT sp MATCHES "^([0-9]+) ([0-9]+)$")
  message(FATAL_ERROR "I894a3: fixture did not start (${sp})")
endif()
set(UDP "${CMAKE_MATCH_1}")
set(HTTP "${CMAKE_MATCH_2}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
# I894a5: the per-server delta state lives in the cache dir, so every step gets its own (all fixtures share one UDN).
file(REMOVE_RECURSE "${WORK}/dlna-cache")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/s1")

# 1. Scan by description URL.
execute_process(COMMAND "${CLI}" library sync --db "${DB}" --now 2000 dlna "http://127.0.0.1:${HTTP}/desc.xml"
  OUTPUT_VARIABLE so ERROR_VARIABLE se RESULT_VARIABLE src TIMEOUT 60)
if(NOT src EQUAL 0 OR NOT so MATCHES "listing_rows=153 " OR NOT so MATCHES "skipped_rows=0 " OR NOT so MATCHES "db_songs=153")
  message(FATAL_ERROR "I894a3: want 153 rows (150 + 3 in the sub-container) rc=${src}\n${so}${se}")
endif()
file(READ "${PORT}.requests" rq)
foreach(b "0:0:100" "1:0:100" "1:100:100" "1$sub:0:100")
  string(FIND "${rq}" "browse=${b}\n" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "I894a3: fixture never saw browse=${b}\n${rq}")
  endif()
endforeach()

# 2. Discover.
set(ENV{SELECTA_DLNA_SSDP} "127.0.0.1:${UDP}")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/s2")
execute_process(COMMAND "${CLI}" library sync --db "${DB2}" --now 2000 dlna discover
  OUTPUT_VARIABLE so2 ERROR_VARIABLE se2 RESULT_VARIABLE src2 TIMEOUT 60)
if(NOT src2 EQUAL 0 OR NOT so2 MATCHES "listing_rows=153 " OR NOT so2 MATCHES "db_songs=153"
   OR NOT se2 MATCHES "dlna: server Fixture Media & Music control http://127.0.0.1:${HTTP}/upnp/cd/control")
  message(FATAL_ERROR "I894a3: discover scan failed rc=${src2}\n${so2}${se2}")
endif()
# 2b. I1072: the UI's Sync button sends the source home (LIBRARY_SYNC dlna
#     "http://www.upnp.org/", sel_uim_sync_line). The home means discover:
#     same 153 rows, and the discover server line on stderr is the sentinel.
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/s2h")
execute_process(COMMAND "${CLI}" library sync --db "${DB2}-home" --now 2000 dlna "http://www.upnp.org/"
  OUTPUT_VARIABLE soh ERROR_VARIABLE seh RESULT_VARIABLE srch TIMEOUT 60)
if(NOT srch EQUAL 0 OR NOT soh MATCHES "listing_rows=153 " OR NOT soh MATCHES "db_songs=153"
   OR NOT seh MATCHES "dlna: server Fixture Media & Music control http://127.0.0.1:${HTTP}/upnp/cd/control")
  message(FATAL_ERROR "I1072: sync with the source home did not discover rc=${srch}\n${soh}${seh}")
endif()
file(READ "${PORT}.requests" rq)
if(NOT rq MATCHES "ssdp_search=urn:schemas-upnp-org:device:MediaServer:1")
  message(FATAL_ERROR "I894a3: no M-SEARCH reached the fixture\n${rq}")
endif()

# 2b. I894a4: a Synology-like tree lists the same 15 files under Artist, Album, Genre and Folder views. With a folder
# container the scan walks only root > Music > Folder (5 Browse requests: 0, m, f, f$d1, f$d2); without one it walks
# everything and the repeated res URLs are dropped. Both store each file once; the folder walk asks for fewer pages.
function(syn_sync tree outvar)
  set(sport "${WORK}/dlna-${tree}-port")
  set(sdb "${WORK}/dlna-${tree}.db")
  file(REMOVE_RECURSE "${sport}" "${sport}.requests" "${sdb}")
  set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/${tree}")
  execute_process(COMMAND sh -c "python3 -I '${SRV}' '${sport}' 180 '${MP3}' '${tree}' >/dev/null 2>&1 &")
  foreach(i RANGE 50)
    if(EXISTS "${sport}")
      file(READ "${sport}" sp2)
      if(NOT sp2 STREQUAL "")
        break()
      endif()
    endif()
    execute_process(COMMAND sleep 0.1)
  endforeach()
  string(STRIP "${sp2}" sp2)
  if(NOT sp2 MATCHES "^([0-9]+) ([0-9]+)$")
    message(FATAL_ERROR "I894a4: ${tree} fixture did not start (${sp2})")
  endif()
  execute_process(COMMAND "${CLI}" library sync --db "${sdb}" --now 2000 dlna "http://127.0.0.1:${CMAKE_MATCH_2}/desc.xml"
    OUTPUT_VARIABLE so3 ERROR_VARIABLE se3 RESULT_VARIABLE src3 TIMEOUT 60)
  if(NOT src3 EQUAL 0 OR NOT so3 MATCHES "listing_rows=15 " OR NOT so3 MATCHES "db_songs=15")
    message(FATAL_ERROR "I894a4: ${tree}: want each of the 15 files stored once rc=${src3}\n${so3}${se3}")
  endif()
  file(READ "${sport}.requests" rq3)
  string(REGEX MATCHALL "browse=[^\n]*" bl "${rq3}")
  list(LENGTH bl cnt)
  set(${outvar} ${cnt} PARENT_SCOPE)
  set(${outvar}_log "${se3}" PARENT_SCOPE)
endfunction()
syn_sync("synology" folder_requests)
syn_sync("synology-plain" full_requests)
if(NOT folder_requests EQUAL 5 OR NOT folder_requests_log MATCHES "walking the folder view")
  message(FATAL_ERROR "I894a4: the folder walk wanted 5 Browse requests, saw ${folder_requests}\n${folder_requests_log}")
endif()
if(NOT full_requests_log MATCHES "walking the whole tree" OR NOT full_requests_log MATCHES "45 repeated res URLs"
   OR NOT full_requests GREATER folder_requests)
  message(FATAL_ERROR "I894a4: the fallback must walk everything (${full_requests} requests) and drop repeats\n${full_requests_log}")
endif()

# 2c. I894a5: delta sync. A fixture per mode: "" = ContentDirectory:1 (SystemUpdateID only), "cd3" = ContentDirectory:3
# (GetServiceResetToken + Search by objectUpdateID). The server is changed through GET /admin/add and /admin/del.
function(delta_fixture tree outport outfile)
  set(dport "${WORK}/dlna-delta-${tree}-port")
  file(REMOVE_RECURSE "${dport}" "${dport}.requests")
  execute_process(COMMAND sh -c "python3 -I '${SRV}' '${dport}' 180 '${MP3}' '${tree}' >/dev/null 2>&1 &")
  foreach(i RANGE 50)
    if(EXISTS "${dport}")
      file(READ "${dport}" dp)
      if(NOT dp STREQUAL "")
        break()
      endif()
    endif()
    execute_process(COMMAND sleep 0.1)
  endforeach()
  string(STRIP "${dp}" dp)
  if(NOT dp MATCHES "^([0-9]+) ([0-9]+)$")
    message(FATAL_ERROR "I894a5: ${tree} fixture did not start (${dp})")
  endif()
  set(${outport} ${CMAKE_MATCH_2} PARENT_SCOPE)
  set(${outfile} "${dport}.requests" PARENT_SCOPE)
endfunction()

# Syncs and returns the stdout / stderr plus the Browse lines the fixture logged since the previous call.
function(delta_sync tree port reqfile want_rows tag)
  set(db "${WORK}/dlna-delta-${tree}.db")
  if(EXISTS "${reqfile}")
    file(READ "${reqfile}" before)
  else()
    set(before "")
  endif()
  string(LENGTH "${before}" blen)
  execute_process(COMMAND "${CLI}" library sync --db "${db}" --now 2000 dlna "http://127.0.0.1:${port}/desc.xml"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  if(NOT rc EQUAL 0 OR NOT o MATCHES "listing_rows=${want_rows} " OR NOT o MATCHES "db_songs=${want_rows}")
    message(FATAL_ERROR "I894a5: ${tag}: want ${want_rows} rows rc=${rc}\n${o}${e}")
  endif()
  file(READ "${reqfile}" after)
  string(SUBSTRING "${after}" ${blen} -1 fresh)
  string(REGEX MATCHALL "browse=[^\n]*" bl "${fresh}")
  set(delta_browse "${bl}" PARENT_SCOPE)
  set(delta_log "${e}" PARENT_SCOPE)
  set(delta_fresh "${fresh}" PARENT_SCOPE)
endfunction()

function(admin port op cid num)
  execute_process(COMMAND curl -s -m 5 "http://127.0.0.1:${port}/admin/${op}?c=${cid}&n=${num}" RESULT_VARIABLE crc)
  if(NOT crc EQUAL 0)
    message(FATAL_ERROR "I894a5: admin ${op} failed rc=${crc}")
  endif()
endfunction()

# CD:1: unchanged SystemUpdateID = 0 Browse requests and the rows are kept; a change = a full walk that adds the new
# items and removes the vanished ones.
delta_fixture("" d1port d1req)
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/d1")
file(REMOVE_RECURSE "${WORK}/dlna-delta-.db" "${WORK}/dlna-cache/d1")
delta_sync("" ${d1port} ${d1req} 153 "cd1 first")
list(LENGTH delta_browse n_first)
if(n_first LESS 4)
  message(FATAL_ERROR "I894a5: the first sync must walk the tree (${n_first} Browse requests)")
endif()
delta_sync("" ${d1port} ${d1req} 153 "cd1 unchanged")
list(LENGTH delta_browse n_same)
if(NOT n_same EQUAL 0 OR NOT delta_log MATCHES "SystemUpdateID 1 unchanged, no Browse needed \\(153 stored rows kept\\)")
  message(FATAL_ERROR "I894a5: an unchanged SystemUpdateID must make 0 Browse requests (saw ${n_same})\n${delta_fresh}${delta_log}")
endif()
admin(${d1port} add "1$sub" 250)
admin(${d1port} add "1$sub" 251)
admin(${d1port} del "1" 5)
delta_sync("" ${d1port} ${d1req} 154 "cd1 changed")
list(LENGTH delta_browse n_changed)
if(n_changed LESS 4 OR NOT delta_log MATCHES "1 vanished rows removed")
  message(FATAL_ERROR "I894a5: a changed SystemUpdateID must walk again and drop the vanished row (${n_changed})\n${delta_log}")
endif()

# I894a6: the state belongs to the library db. A fresh db (or one whose source rows were removed) with the SAME cache dir
# must walk in full and bring the rows back, not say "unchanged" from a state kept somewhere else.
file(REMOVE "${WORK}/dlna-delta-.db")
delta_sync("" ${d1port} ${d1req} 154 "cd1 fresh db")
list(LENGTH delta_browse n_fresh)
if(n_fresh LESS 4 OR delta_log MATCHES "unchanged")
  message(FATAL_ERROR "I894a6: a fresh db must walk in full (${n_fresh} Browse requests)\n${delta_log}")
endif()
delta_sync("" ${d1port} ${d1req} 154 "cd1 unchanged after fresh db")
list(LENGTH delta_browse n_again)
if(NOT n_again EQUAL 0)
  message(FATAL_ERROR "I894a6: the state stored with the fresh db must serve the next sync (${n_again} Browse requests)")
endif()

# CD:3: one changed container is found by Search and re-browsed alone, its rows updated.
delta_fixture("cd3" d3port d3req)
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/d3")
file(REMOVE_RECURSE "${WORK}/dlna-delta-cd3.db" "${WORK}/dlna-cache/d3")
delta_sync("cd3" ${d3port} ${d3req} 153 "cd3 first")
admin(${d3port} add "1$sub" 260)
delta_sync("cd3" ${d3port} ${d3req} 154 "cd3 one container changed")
list(LENGTH delta_browse n_one)
if(NOT n_one EQUAL 1 OR NOT delta_browse STREQUAL "browse=1$sub:0:100" OR NOT delta_fresh MATCHES "search=1\n"
   OR NOT delta_log MATCHES "container 1[$]sub changed, re-browsing it alone")
  message(FATAL_ERROR "I894a5: only the changed container may be browsed (saw ${delta_browse})\n${delta_fresh}${delta_log}")
endif()
admin(${d3port} del "1$sub" 260)
delta_sync("cd3" ${d3port} ${d3req} 153 "cd3 row removed")
list(LENGTH delta_browse n_del)
if(NOT n_del EQUAL 1 OR NOT delta_log MATCHES "1 vanished rows removed")
  message(FATAL_ERROR "I894a5: the re-browse must drop the vanished row (${delta_browse})\n${delta_log}")
endif()
delta_sync("cd3" ${d3port} ${d3req} 153 "cd3 unchanged")
list(LENGTH delta_browse n_none)
if(NOT n_none EQUAL 0)
  message(FATAL_ERROR "I894a5: unchanged cd3 server must make 0 Browse requests (${delta_browse})")
endif()

# 3. Play one song of the sub-container.
set(KEY "dlna:Artist-201/Track-201/http://127.0.0.1:${HTTP}/media/201.mp3?a=1&b=2")
file(WRITE "${WORK}/dlna.sel"
  "@dump ${WORK}/dlna.raw\nOPEN ${KEY}\nPLAY\n@render 22050\n@sleep 300\n@render 22050\n@stream_source\n@stream_live\nSTATUS\nSTOP\n")
execute_process(COMMAND "${CLI}" script "${WORK}/dlna.sel" --db "${DB}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 40)
if(NOT rc EQUAL 0 OR o MATCHES "ERROR" OR e MATCHES "ERROR")
  message(FATAL_ERROR "I894a3: script failed rc=${rc}\n${o}${e}")
endif()
# I1393: playing one DLNA song after the 153-song sync queues only that song, never the whole source.
if(NOT "${o}${e}" MATCHES "queue_pos=[01]/[01][^0-9]")
  message(FATAL_ERROR "I1393: one played DLNA song must not queue the source\n${o}")
endif()
if(NOT o MATCHES "STREAMSOURCE resolves=[1-9]")
  message(FATAL_ERROR "I894a3: the song was not resolved through the source\n${o}")
endif()
if(NOT o MATCHES "STREAMLIVE opens=[1-9]")
  message(FATAL_ERROR "I894a3: the res URL did not open through sel_live\n${o}")
endif()
file(READ "${PORT}.requests" rq)
if(NOT rq MATCHES "media_get=/media/201.mp3")
  message(FATAL_ERROR "I894a3: the fixture never served the media file\n${rq}")
endif()
file(READ "${WORK}/dlna.raw" hex HEX)
if(NOT hex MATCHES "[1-9a-f]")
  message(FATAL_ERROR "I894a3: the render is silent (played samples = 0)")
endif()
# I1410: rows synced before the title split sat under the server name ("Fixture Media & Music/<title>/<url>"). A walk
# re-keys such a row to "Legacy Band/Old Tune/<url>", and its history and playlist rows follow (no orphans, one song row).
delta_fixture(legacy lport lreq)
set(LDB "${WORK}/dlna-legacy.db")
file(REMOVE "${LDB}")
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/l1")
execute_process(COMMAND "${CLI}" library sync --db "${LDB}" --now 2000 dlna "http://127.0.0.1:${lport}/desc.xml"
  OUTPUT_VARIABLE lo ERROR_VARIABLE le RESULT_VARIABLE lrc TIMEOUT 60)
execute_process(COMMAND python3 -I -c "
import sqlite3, sys
c = sqlite3.connect(sys.argv[1])
(k, p) = c.execute(\"SELECT key, path FROM songs WHERE source='dlna' AND path LIKE 'Legacy Band/Old Tune/%'\").fetchone()
op = 'Fixture Media & Music/Legacy_Band_-_Old_Tune/' + p.split('/', 2)[2]
c.execute('UPDATE songs SET key=?, path=? WHERE key=?', ('dlna:' + op, op, k))
c.execute(\"UPDATE files SET path=? WHERE source='dlna' AND path=?\", (op, p))
c.execute('INSERT INTO history(key, played_at) VALUES(?, 1)', ('dlna:' + op,))
c.execute('INSERT INTO playlist_entries(playlist_id, pos, key) VALUES(1, 0, ?)', ('dlna:' + op,))
# a library synced before the re-key holds a v1 state with the same SystemUpdateID
st = c.execute(\"SELECT key, value FROM source_state WHERE source='dlna'\").fetchall()
assert st, 'no dlna state stored'
for (sk, v) in st:
    v = v.encode() if isinstance(v, str) else bytes(v)
    c.execute(\"UPDATE source_state SET value=? WHERE source='dlna' AND key=?\", (v.replace(b'selecta-dlna-state 2', b'selecta-dlna-state 1', 1), sk))
c.commit()
" "${LDB}" RESULT_VARIABLE lseed ERROR_VARIABLE lseede)
if(NOT lrc EQUAL 0 OR NOT lseed EQUAL 0)
  message(FATAL_ERROR "I1410: legacy seed failed rc=${lrc} seed=${lseed}\n${lo}${le}${lseede}")
endif()
set(ENV{SELECTA_CACHE_DIR} "${WORK}/dlna-cache/l2")
execute_process(COMMAND "${CLI}" library sync --db "${LDB}" --now 2001 dlna "http://127.0.0.1:${lport}/desc.xml"
  OUTPUT_VARIABLE lo2 ERROR_VARIABLE le2 RESULT_VARIABLE lrc2 TIMEOUT 60)
execute_process(COMMAND python3 -I -c "
import sqlite3, sys
c = sqlite3.connect(sys.argv[1])
n = c.execute(\"SELECT COUNT(*) FROM songs WHERE source='dlna' AND name LIKE '%Old Tune%'\").fetchone()[0]
h = c.execute(\"SELECT key FROM history\").fetchall()
e = c.execute(\"SELECT key FROM playlist_entries\").fetchall()
want = [r[0] for r in c.execute(\"SELECT key FROM songs WHERE path LIKE 'Legacy Band/Old Tune/%'\").fetchall()]
print('songs=%d history=%s entries=%s want=%s' % (n, h, e, want))
sys.exit(0 if n == 1 and len(want) == 1 and h == [(want[0],)] and e == [(want[0],)] else 1)
" "${LDB}" OUTPUT_VARIABLE lchk RESULT_VARIABLE lrc3)
if(NOT lrc2 EQUAL 0 OR NOT lrc3 EQUAL 0)
  message(FATAL_ERROR "I1410: legacy rows were not re-keyed rc=${lrc2}\n${lchk}\n${lo2}${le2}")
endif()

message(STATUS "dlna_ok")
