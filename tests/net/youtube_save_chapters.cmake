# Row I285n2f (design 2026-11-25-i285n2-merge-saved-row sections 5, 10, decision D5): SOURCE_SAVE keeps the chapters of yt-dlp's info
# JSON as sticker `chapters` on the saved file (<start_ms>\t<title> lines), and a play of that file shows them (chapters_poll fallback).
# Hermetic: a fake yt-dlp writes the 7-chapter fixture where --write-info-json -o infojson:<name> asks and serves a local .mod.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSONG=<a .mod> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/yt-save-chapters")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/lib")
file(MAKE_DIRECTORY "${dir}/tmp")
set(db "${dir}/a.db")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{TMPDIR} "${dir}/tmp") # the spool (and its info JSON) stays inside the test dir
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do case \"$a\" in infojson:*) cp '${CMAKE_CURRENT_LIST_DIR}/../fixtures/youtube/chapters-info.json' \"\${a#infojson:}.info.json\";; esac; done
cat '${SONG}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin:$ENV{PATH}")

set(online "youtube:fje24b_ciM0")
set(file "${dir}/lib/fje24b_ciM0.mod")

# STATUS pumps until the write queue is empty: the save ran and its chapters sticker op went through
file(WRITE "${dir}/s.sel" "SOURCE_SAVE ${online} ${dir}/lib\n@scan_stats\nSTATUS\n")
execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if("${o}${e}" MATCHES "save_failed|not_a_stream|library_busy" OR NOT EXISTS "${file}")
  message(FATAL_ERROR "I285n2f: the save failed\n${o}${e}")
endif()

execute_process(COMMAND "${SQLITE3}" "${db}" "SELECT value FROM stickers WHERE key='local:${file}' AND name='chapters'"
  OUTPUT_VARIABLE v RESULT_VARIABLE rc)
string(REGEX MATCHALL "[0-9]+\t[^\n]*\n" lines "${v}")
list(LENGTH lines n)
if(NOT rc EQUAL 0 OR NOT n EQUAL 7 OR NOT v MATCHES "^0\tParc Ranger\n")
  message(FATAL_ERROR "I285n2f: chapters sticker: want 7 lines starting '0<tab>Parc Ranger', got ${n} (rc=${rc})\n${v}\n${o}${e}")
endif()

# the spool goes away; the file still shows its chapters from the sticker
file(REMOVE_RECURSE "${dir}/tmp")
file(MAKE_DIRECTORY "${dir}/tmp")
# the sticker read is a nowait read: a library busy with the open defers it and chapters_poll asks again a second later
file(WRITE "${dir}/p.sel" "OPEN ${file}\nPLAY\n@render 4410\n@sleep 1500\n@render 4410\n@chapters\n")
execute_process(COMMAND "${CLI}" script "${dir}/p.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if(NOT "${o}${e}" MATCHES "CHAPTERS yt_chapters=[0-9]+ chapter_count=7 chapter_index=0 title=Parc Ranger\n")
  message(FATAL_ERROR "I285n2f: the saved file shows no chapters from the sticker\n${o}${e}")
endif()
message(STATUS "youtube_save_chapters_ok")
