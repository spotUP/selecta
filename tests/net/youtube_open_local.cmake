# Row I285n2d2 (design 2026-11-25-i285n2-merge-saved-row, "Merge, file wins"): OPEN of a YouTube key whose saved local file owns it by
# sticker origin plays the local file (sel_library_best_source falls back to the origin sticker), and adds no online songs row.
# Control: with the file gone from disk the OPEN is no redirect. Hermetic: a failing fake yt-dlp, so a missed redirect cannot stream.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell> -DSONG=<a .mod file>
set(dir "${WORK}/yt-open-local")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/lib" "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh\nexit 1\n")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_YTMUSIC} "0")
set(online "youtube:aaaaaaaaaaa")
set(file "${dir}/lib/aaaaaaaaaaa.mod")
set(fkey "local:${file}")
file(COPY_FILE "${SONG}" "${file}")

function(sql out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${dir}/lib.db" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2d2: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(run out)
  file(WRITE "${dir}/s.sel" "OPEN ${online}\n@dup_stats\n")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${dir}/lib.db" OUTPUT_VARIABLE o ERROR_VARIABLE e TIMEOUT 60)
  message(STATUS "${o}${e}")
  set(${out} "${o}${e}" PARENT_SCOPE)
endfunction()

file(WRITE "${dir}/init.sel" "@sleep 300\n")
execute_process(COMMAND "${CLI}" script "${dir}/init.sel" --db "${dir}/lib.db" OUTPUT_QUIET ERROR_QUIET TIMEOUT 60)
sql(x "INSERT INTO songs(key,source,path) VALUES('${fkey}','local','${file}');
       INSERT INTO stickers(key,name,value) VALUES('${fkey}','origin','${online}');")

# linked and on disk: the OPEN reads the saved file
run(o)
if(NOT o MATCHES "DUP redirects=1 played=${file}")
  message(FATAL_ERROR "I285n2d2: OPEN of the linked online key did not play the saved file\n${o}")
endif()
sql(n "SELECT count(*) FROM songs WHERE key='${online}'")
if(NOT n STREQUAL "0")
  message(FATAL_ERROR "I285n2d2: OPEN added an online row (${n})")
endif()

# control: the file is gone, no redirect to a missing path
file(REMOVE "${file}")
run(o)
if(NOT o MATCHES "DUP redirects=0")
  message(FATAL_ERROR "I285n2d2: OPEN redirected to a missing file\n${o}")
endif()

set(ENV{PATH} "${realpath}")
message("youtube_open_local_ok")
