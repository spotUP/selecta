# Row I285n2j3 (design 2026-11-25-i285n2-merge-saved-row section 7, D4a): queue entries that name a saved file whose file is gone
# (by its local: key or its plain path) name the origin key once the rescan re-keys the row, like wq_merge_origin_done does for a save.
# Hermetic: a failing fake yt-dlp, so nothing streams.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/origin-missing-queue")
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
    message(FATAL_ERROR "I285n2j3: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

file(WRITE "${dir}/init.sel" "@sleep 300\n")
execute_process(COMMAND "${CLI}" script "${dir}/init.sel" --db "${dir}/lib.db" OUTPUT_QUIET ERROR_QUIET TIMEOUT 60)
sql(x "INSERT INTO songs(key,source,path) VALUES('${fkey}','local','${file}');
       INSERT INTO stickers(key,name,value) VALUES('${fkey}','origin','${online}');")

# both spellings of the missing file are queued; @scan_stats pumps until the scan ends (the merge is queued), STATUS until it ran
file(WRITE "${dir}/s.sel" "QUEUE_ADD ${fkey}\nQUEUE_ADD ${file}\n@queue_keys\nLIBRARY_SCAN ${dir}/lib\n@scan_stats\nSTATUS\n@queue_keys\n")
execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${dir}/lib.db" OUTPUT_VARIABLE o ERROR_VARIABLE e TIMEOUT 60)
message(STATUS "${o}${e}")
if(NOT o MATCHES "QUEUE_KEYS ${fkey} ${file}\n")
  message(FATAL_ERROR "I285n2j3: the two queue entries were not added\n${o}${e}")
endif()
if(NOT o MATCHES "QUEUE_KEYS ${online} ${online}\n")
  message(FATAL_ERROR "I285n2j3: after the re-key the queue entries do not name ${online}\n${o}${e}")
endif()
sql(row "SELECT source FROM songs WHERE key='${online}'")
if(NOT row STREQUAL "online")
  message(FATAL_ERROR "I285n2j3: rescan did not re-key the row to ${online} (source='${row}')")
endif()

set(ENV{PATH} "${realpath}")
message("library_origin_missing_queue_ok")
