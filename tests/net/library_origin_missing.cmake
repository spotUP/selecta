# Row I285n2j (design 2026-11-25-i285n2-merge-saved-row section 11 row 10, D4a): a saved file row whose file is gone falls back to its
# online origin. OPEN of the file plays the origin key (sel_library_best_source returns 2, log file_missing_online), and a rescan re-keys
# the row to the origin key with its user rows (rating, history) intact. Hermetic: a failing fake yt-dlp, so nothing streams.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/origin-missing")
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
set(file "${dir}/lib/aaaaaaaaaaa.mod") # never written: the saved file is gone
set(fkey "local:${file}")

function(sql out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${dir}/lib.db" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2j: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(run out body)
  file(WRITE "${dir}/s.sel" "${body}")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${dir}/lib.db" OUTPUT_VARIABLE o ERROR_VARIABLE e TIMEOUT 60)
  message(STATUS "${o}${e}")
  set(${out} "${o}${e}" PARENT_SCOPE)
endfunction()

file(WRITE "${dir}/init.sel" "@sleep 300\n")
execute_process(COMMAND "${CLI}" script "${dir}/init.sel" --db "${dir}/lib.db" OUTPUT_QUIET ERROR_QUIET TIMEOUT 60)
sql(x "INSERT INTO songs(key,source,path) VALUES('${fkey}','local','${file}');
       INSERT INTO stickers(key,name,value) VALUES('${fkey}','origin','${online}');
       INSERT INTO ratings(key,rating) VALUES('${fkey}',4);
       INSERT INTO history(key,played_at) VALUES('${fkey}',1700000000);")

# file gone: OPEN of the saved file plays the origin key
run(o "OPEN ${file}\n@dup_stats\n")
if(NOT o MATCHES "DUP redirects=1 played=${online}")
  message(FATAL_ERROR "I285n2j: OPEN of the missing saved file did not play its origin\n${o}")
endif()

# rescan: the row re-keys to the origin with its data
run(o "LIBRARY_SCAN ${dir}/lib\n@scan_stats\nSTATUS\n")
sql(row "SELECT source FROM songs WHERE key='${online}'")
if(NOT row STREQUAL "online")
  message(FATAL_ERROR "I285n2j: rescan did not re-key the row to ${online} (source='${row}')\n${o}")
endif()
sql(n "SELECT (SELECT count(*) FROM songs WHERE key='${fkey}') || ',' || (SELECT count(*) FROM stickers WHERE name='origin')
       || ',' || (SELECT rating FROM ratings WHERE key='${online}') || ',' || (SELECT count(*) FROM history WHERE key='${online}')")
if(NOT n STREQUAL "0,0,4,1")
  message(FATAL_ERROR "I285n2j: after the re-key file rows,origin stickers,rating,history = ${n}, want 0,0,4,1")
endif()

set(ENV{PATH} "${realpath}")
message("library_origin_missing_ok")
