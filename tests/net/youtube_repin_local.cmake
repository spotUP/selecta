# Row I285n2d (design 2026-11-25-i285n2-merge-saved-row section 3, re-pin guard): once a saved local file is linked to a YouTube key by
# sticker origin, pinning that search hit (SOURCE_PIN, the call queue_insert / OPEN make) adds no online songs row. A db without the
# sticker pins normally (control). Hermetic: a fake yt-dlp answers the search.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/yt-repin-local")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_YTMUSIC} "0")
set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")
set(online "youtube:aaaaaaaaaaa")
set(fkey "local:${dir}/lib/aaaaaaaaaaa.mod")

function(sql db out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${db}" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2d: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(run db text)
  file(WRITE "${dir}/s.sel" "${text}")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  message(STATUS "${o}${e}")
  if("${o}${e}" MATCHES "not_a_hit|library_busy")
    message(FATAL_ERROR "I285n2d: the run reported an error\n${o}${e}")
  endif()
endfunction()

# linked: the sticker names the online key, no online row exists
set(linked "${dir}/linked.db")
run("${linked}" "@sleep 300\n")
sql("${linked}" x "INSERT INTO songs(key,source,path) VALUES('${fkey}','local','${dir}/lib/aaaaaaaaaaa.mod');
                   INSERT INTO stickers(key,name,value) VALUES('${fkey}','origin','${online}');")
run("${linked}" "SOURCE_SEARCH youtube chip\n@search_wait\nSOURCE_PIN ${online}\n@sleep 2000\n")
sql("${linked}" n "SELECT count(*) FROM songs WHERE key='${online}'")
if(NOT n STREQUAL "0")
  message(FATAL_ERROR "I285n2d: a linked key was pinned back as an online row (${n})")
endif()
sql("${linked}" n "SELECT count(*) FROM songs WHERE key='${fkey}'")
if(NOT n STREQUAL "1")
  message(FATAL_ERROR "I285n2d: the file row is gone (${n})")
endif()

# control: no sticker, the same pin writes the online row
set(plain "${dir}/plain.db")
run("${plain}" "SOURCE_SEARCH youtube chip\n@search_wait\nSOURCE_PIN ${online}\n@sleep 2000\n")
sql("${plain}" n "SELECT count(*) FROM songs WHERE key='${online}'")
if(NOT n STREQUAL "1")
  message(FATAL_ERROR "I285n2d: control pin wrote ${n} online rows, want 1")
endif()

set(ENV{PATH} "${realpath}")
message("youtube_repin_local_ok")
