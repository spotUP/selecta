# Row I285o4 (design 2026-11-24-i285o-chapters-thumbs-lyrics.md section 3): the thumbnail of a YouTube song is its cover, over the local fixture.
#  1. maxresdefault answers: one request, one cover;  2. maxresdefault is a 404: hqdefault is asked next, one cover;
#  3. a repeat sends no request (the cover row is the cache);  4. no Demozoo request for a youtube key;  5. SELECTA_ART_SCRAPE=off stores nothing.
# -DCLI=<selecta-cli> -DWORK=<fixture work dir>
file(READ "${WORK}/port" port)
string(STRIP "${port}" port)
set(fx "http://127.0.0.1:${port}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "yt.thumb.test=${fx},hippoplayer.se=${fx},fixture.test=${fx}")  # fixture.test: count_requests reads /__fixture/log through it
set(ENV{SELECTA_ART_YT_BASE} "http://yt.thumb.test")
set(ENV{SELECTA_ART_DZ_URL} "http://hippoplayer.se")
unset(ENV{SELECTA_ART_SCRAPE})
set(empty "${WORK}/ytt-lib")
file(MAKE_DIRECTORY "${empty}")

function(run db key out_var)
  execute_process(COMMAND "${CLI}" library scan --db "${db}" --demozoo "${key}" "${empty}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285o4: library scan --demozoo failed rc=${rc}\n${o}${e}")
  endif()
  set(${out_var} "${o}" PARENT_SCOPE)
endfunction()

function(want what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285o4 ${what}: no match for '${pattern}' in\n${text}")
  endif()
endfunction()

function(count_requests pattern out_var)
  execute_process(COMMAND "${CLI}" fetch http://fixture.test/__fixture/log --out "${WORK}/ytt-log.json" OUTPUT_VARIABLE lo)
  file(READ "${WORK}/ytt-log.json" log)
  if(NOT log MATCHES "^\\[")  # an unread log would make every "expected 0" pass
    message(FATAL_ERROR "I285o4: fixture log not read (fixture.test unmapped?)\n${lo}")
  endif()
  string(REGEX MATCHALL "${pattern}" hits "${log}")
  list(LENGTH hits n)
  set(${out_var} ${n} PARENT_SCOPE)
endfunction()

function(expect what pattern n)
  count_requests("${pattern}" got)
  if(NOT got EQUAL ${n})
    message(FATAL_ERROR "I285o4 ${what}: ${got} requests of ${pattern}, expected ${n}")
  endif()
endfunction()

# maxres answers: it is the cover, hqdefault is never asked
set(db "${WORK}/ytt-a.db")
file(REMOVE "${db}")
run("${db}" "youtube:BBBBBBBBBBB" a)
want("maxres is the cover" "${a}" "demozoo_shots=1 ")
expect("maxres asked once" "/vi/BBBBBBBBBBB/maxresdefault.jpg" 1)
expect("no hq after a maxres hit" "/vi/BBBBBBBBBBB/hqdefault.jpg" 0)
run("${db}" "youtube:BBBBBBBBBBB" a2)
expect("repeat sends nothing" "/vi/BBBBBBBBBBB/" 1)

# maxres is a 404: hqdefault is the cover
set(db "${WORK}/ytt-b.db")
file(REMOVE "${db}")
run("${db}" "youtube:AAAAAAAAAAA" b)
want("404 falls back to hqdefault" "${b}" "demozoo_shots=1 ")
expect("hq asked once" "/vi/AAAAAAAAAAA/hqdefault.jpg" 1)
run("${db}" "youtube:AAAAAAAAAAA" b2)
expect("repeat sends nothing" "/vi/AAAAAAAAAAA/" 2)

# a youtube key never asks Demozoo
expect("no Demozoo request" "/api/demozoo/" 0)

# revert proof: scraping off stores nothing
set(db "${WORK}/ytt-off.db")
file(REMOVE "${db}")
set(ENV{SELECTA_ART_SCRAPE} "off")
run("${db}" "youtube:BBBBBBBBBBB" c)
want("off stores nothing" "${c}" "demozoo_shots=0 ")
message(STATUS "youtube_thumb_ok")
