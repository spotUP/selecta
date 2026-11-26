# Row I285j3 (design 2026-11-24-i285o-chapters-thumbs-lyrics.md section 3, same dz_step branch as the thumbnail): the description of a
# YouTube song comes from `yt-dlp --skip-download --no-playlist --print %(description)s` on the library job thread and is cached as
# artwork kind 'yt_desc'. Hermetic: a fake yt-dlp prints a fixed text, no network (the thumbnail base is an unmapped host).
#  1. one run stores the text;  2. a repeat runs no yt-dlp (the row is the cache);  3. a failing helper stores nothing.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/yt-desc")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(MAKE_DIRECTORY "${dir}/lib")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/bin")
set(ENV{PATH} "${dir}/bin:$ENV{PATH}") # the fake wins over a real yt-dlp (YTDLP_PATH_SETUP appends the dirs)
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_ART_YT_BASE} "http://127.0.0.1:9") # thumbnail: refused at once
unset(ENV{SELECTA_ART_SCRAPE})
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
echo \"$*\" >> '${dir}/runs'
[ -f '${dir}/fail' ] && exit 1
printf 'Line one\\nLine two\\n'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

function(run db key)
  execute_process(COMMAND "${CLI}" library scan --db "${db}" --demozoo "${key}" "${dir}/lib"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285j3: library scan --demozoo failed rc=${rc}\n${o}${e}")
  endif()
endfunction()

function(desc db out_var)
  execute_process(COMMAND "${SQLITE3}" "${db}" "SELECT CAST(data AS TEXT) FROM artwork WHERE kind='yt_desc'"
    OUTPUT_VARIABLE v RESULT_VARIABLE rc)
  set(${out_var} "${v}" PARENT_SCOPE)
endfunction()

set(db "${dir}/a.db")
run("${db}" "youtube:BBBBBBBBBBB")
desc("${db}" v)
if(NOT v MATCHES "^Line one\nLine two")
  message(FATAL_ERROR "I285j3: yt_desc row: want 'Line one\\nLine two', got '${v}'")
endif()
file(READ "${dir}/runs" runs)
if(NOT runs MATCHES "--skip-download --no-playlist --print %\\(description\\)s https://www.youtube.com/watch\\?v=BBBBBBBBBBB")
  message(FATAL_ERROR "I285j3: yt-dlp argv: ${runs}")
endif()
run("${db}" "youtube:BBBBBBBBBBB")
file(STRINGS "${dir}/runs" lines)
list(LENGTH lines n)
if(NOT n EQUAL 1)
  message(FATAL_ERROR "I285j3: repeat ran yt-dlp again (${n} runs)")
endif()

# a failing helper stores nothing (asked again on the next open)
file(WRITE "${dir}/fail" "")
set(db "${dir}/b.db")
run("${db}" "youtube:AAAAAAAAAAA")
desc("${db}" v)
if(NOT v STREQUAL "")
  message(FATAL_ERROR "I285j3: a failed run stored '${v}'")
endif()
message(STATUS "youtube_desc_ok")
