# Row I285n2c (design 2026-11-25-i285n2-merge-saved-row sections 2, 3, 10): SOURCE_SAVE writes the `origin` sticker on the saved file
# and the scan-done merge folds the online songs row into the file row (file wins). Hermetic: a fake yt-dlp serves a local .mod.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod> -DSQLITE3=<sqlite3 shell> -DCASE=merge|conflict|restart|soundcloud
set(dir "${WORK}/yt-save-${CASE}")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/lib")
set(db "${dir}/a.db")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(realpath "$ENV{PATH}")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh\ncat '${SONG}'\n")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin:${realpath}")

function(sql out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${db}" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2c ${CASE}: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(expect what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "I285n2c ${CASE}: ${what}: got '${got}', want '${want}'")
  endif()
endfunction()

function(run_script text)
  file(WRITE "${dir}/s.sel" "${text}")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  message(STATUS "${o}${e}")
  if("${o}${e}" MATCHES "save_failed|not_a_stream|library_busy")
    message(FATAL_ERROR "I285n2c ${CASE}: the run reported an error\n${o}${e}")
  endif()
  set(run_out "${o}${e}" PARENT_SCOPE)
endfunction()

# The CLI pumps the engine only on a command line, never during @sleep: @scan_stats pumps until the scan ends (scan_collect queues
# the merge) and STATUS pumps until the write queue is empty (the merge ran, the queue keys moved, the saved_merged log went out).
set(settle "@scan_stats\nSTATUS\n")

if(CASE STREQUAL "soundcloud")
  set(online "soundcloud:soundcloud.com/some-user/tune")
  set(stem "soundcloudcomsome-usertune")
else()
  set(online "youtube:aaaaaaaaaaa")
  set(stem "aaaaaaaaaaa")
endif()
set(fkey "local:${dir}/lib/${stem}.mod")

# the db exists after an empty run; the online row carries a rating of 2 and two plays, as if searched, rated and played
run_script("@sleep 300\n")
sql(x "INSERT INTO songs(key,source,path) VALUES('${online}','online','${online}');
       INSERT INTO ratings(key,rating) VALUES('${online}',2);
       INSERT INTO history(key,played_at) VALUES('${online}',1);
       INSERT INTO history(key,played_at) VALUES('${online}',2);")

if(CASE STREQUAL "restart")
  # the save ran earlier and the app quit before the scan: the sticker and the file exist, no scan merged yet
  file(COPY_FILE "${SONG}" "${dir}/lib/${stem}.mod")
  sql(x "INSERT INTO stickers(key,name,value) VALUES('${fkey}','origin','${online}');")
  run_script("LIBRARY_SCAN ${dir}/lib\n${settle}")
else()
  if(CASE STREQUAL "conflict")
    # the file row is already known and rated 5 with one play: the file value stays, plays add up
    file(COPY_FILE "${SONG}" "${dir}/lib/${stem}.mod")
    run_script("LIBRARY_SCAN ${dir}/lib\n${settle}")
    sql(x "INSERT INTO ratings(key,rating) VALUES('${fkey}',5); INSERT INTO history(key,played_at) VALUES('${fkey}',3);")
    file(REMOVE "${dir}/lib/${stem}.mod")
    sql(x "DELETE FROM songs WHERE key='${fkey}';")
  endif()
  run_script("SOURCE_SAVE ${online} ${dir}/lib\n${settle}")
  if(NOT run_out MATCHES "saved_merged local:")
    message(FATAL_ERROR "I285n2c ${CASE}: no saved_merged log line (the shells' toast)")
  endif()
endif()

sql(n "SELECT count(*) FROM songs WHERE key='${online}'")
expect("online songs row left" "${n}" "0")
sql(n "SELECT count(*) FROM songs WHERE key='${fkey}'")
expect("file songs row" "${n}" "1")
sql(o "SELECT value FROM stickers WHERE key='${fkey}' AND name='origin'")
expect("origin sticker" "${o}" "${online}")
sql(n "SELECT count(*) FROM ratings WHERE key='${online}' OR key='${fkey}'")
expect("rating rows" "${n}" "1")
sql(r "SELECT rating FROM ratings WHERE key='${fkey}'")
if(CASE STREQUAL "conflict")
  expect("file rating wins" "${r}" "5")
  sql(h "SELECT count(*) FROM history WHERE key='${fkey}'")
  expect("play count is the sum" "${h}" "3")
else()
  expect("rating moved to the file" "${r}" "2")
  sql(h "SELECT count(*) FROM history WHERE key='${fkey}'")
  expect("history moved to the file" "${h}" "2")
endif()
sql(h "SELECT count(*) FROM history WHERE key='${online}'")
expect("history left on the online key" "${h}" "0")

set(ENV{PATH} "${realpath}")
message("youtube_save_merge_ok")
