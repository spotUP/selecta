# Row I285r: Cat Rave source over a local selector-data.min.json fixture (no live network).
#  1. library sync --dump: 4 valid sets become rows (one with a bad id is skipped, one has no genre list, I1555), label "artist, channel year";
#  2. SOURCE_SEARCH by genre text finds the genre's set; `random` returns rows; the data file is fetched once and cached;
#  3. a body of another shape syncs nothing and does not crash.
# -DCLI=<selecta-cli> -DWORK=<fixture work dir>
file(READ "${WORK}/port" port)
string(STRIP "${port}" port)
set(fx "http://127.0.0.1:${port}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "catrave.test=${fx},fixture.test=${fx}")
set(ENV{SELECTA_CATRAVE_BASE} "http://catrave.test")
set(cache "${WORK}/catrave-cache")
file(REMOVE_RECURSE "${cache}")
set(ENV{SELECTA_CACHE_DIR} "${cache}")
set(db "${WORK}/catrave.db")
file(REMOVE "${db}")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285r ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

execute_process(COMMAND "${CLI}" fetch http://fixture.test/__fixture/reset --method POST OUTPUT_VARIABLE o)
execute_process(COMMAND "${CLI}" library sync --db "${db}" --now 2000 --dump catrave "https://thecatrave.com/selector"
  OUTPUT_VARIABLE so ERROR_VARIABLE se RESULT_VARIABLE src TIMEOUT 40)
message(STATUS "${so}${se}")
if(NOT src EQUAL 0)
  message(FATAL_ERROR "I285r: sync rc=${src}\n${so}${se}")
endif()
need("row count" "${so}" "listing_rows=4")
need("set without genre list (I1555)" "${so}" "ddddddddddd")
need("skipped bad id" "${so}" "skipped_rows=1")
need("row id" "${so}" "aaaaaaaaaaa")
need("label" "${so}" "Artist One, Channel Alpha 2019")
if(so MATCHES "Broken Row")
  message(FATAL_ERROR "I285r: a set with an invalid YouTube id was added\n${so}")
endif()

file(WRITE "${WORK}/catrave.sel"
  "SOURCE_SEARCH catrave ambient\n@search_wait\n@source_search\nSOURCE_SEARCH catrave random\n@search_wait\n")
execute_process(COMMAND "${CLI}" script "${WORK}/catrave.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
message(STATUS "${raw}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "I285r: script rc=${rc}\n${raw}")
endif()
need("sentinel: the search ran" "${raw}" "SOURCESEARCH runs=[1-9]")
need("genre hit" "${raw}" "catrave:bbbbbbbbbbb")
need("random done" "${raw}" "search_done")

execute_process(COMMAND "${CLI}" fetch http://fixture.test/__fixture/log --out "${WORK}/catrave-log.json" OUTPUT_VARIABLE lo)
file(READ "${WORK}/catrave-log.json" log)
string(REGEX MATCHALL "selector-data.min.json" hits "${log}")
list(LENGTH hits nhits)
if(NOT nhits EQUAL 1)
  message(FATAL_ERROR "I285r: want the data file fetched once and cached, got ${nhits} requests\n${log}")
endif()

# Bad shape: no rows, soft failure, no crash.
file(REMOVE_RECURSE "${cache}")
set(ENV{SELECTA_CATRAVE_BASE} "http://catrave.test/bad")
file(REMOVE "${db}-bad")
execute_process(COMMAND "${CLI}" library sync --db "${db}-bad" --now 2001 --dump catrave "https://thecatrave.com/selector"
  OUTPUT_VARIABLE bo ERROR_VARIABLE be RESULT_VARIABLE brc TIMEOUT 40)
if(brc GREATER 1 OR bo MATCHES "db_songs=[1-9]")
  message(FATAL_ERROR "I285r: bad shape must give no rows and no crash (rc=${brc})\n${bo}${be}")
endif()

message(STATUS "catrave_search_ok")
