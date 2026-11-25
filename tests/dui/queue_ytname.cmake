# dui-queue-ytname (I1522-YTNAME): a queued youtube:<id> row shows the song title from the library, not the raw
# youtube:<id> path (TV Up Next and the Queue page both read queue_title_show). -DSELECTA -DWORK -DSQLITE3
# I1522-YTNAME2: queue_title_show now asks the shared sel_engine_queue_name (text, MUI, Now Playing lines and view rows use it
# too), so this is that helper's title path against a real library; uim-nppanel covers its file name fallback.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(db "${WORK}/library.db")
set(common --db "${db}" --ui desktop --backend mem --view queue --canvas 1280x800 --clock fixed --stats)
dui_run(init ${common})
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}" INPUT_FILE "${HERE}/fixture_library.sql"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "loading the fixture failed: ${err}")
endif()
execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=ON" "${db}"
  "INSERT INTO songs(key, source, path, name, artist, album, format, added) VALUES ('youtube:aaaaaaaaaaa','youtube','youtube:aaaaaaaaaaa','Chip Dream','','','YouTube',500)"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "seeding the youtube song failed: ${err}")
endif()
file(WRITE "${WORK}/in.txt" "wait 100\nwait 600\n")
dui_run(q ${common} --exec "QUEUE_ADD youtube:aaaaaaaaaaa" --input "${WORK}/in.txt")
if(NOT "${q}" MATCHES "qpath 0 youtube:aaaaaaaaaaa\n")
  message(FATAL_ERROR "the youtube song must be queued:\n${q}")
endif()
if(NOT "${q}" MATCHES "qname 0 Chip Dream\n")
  message(FATAL_ERROR "the queued youtube row must show its library title, not youtube:<id>:\n${q}")
endif()
# I1522-YTNAME4: the Now Playing page's own "Next in Queue" list drew the last part of the path (youtube:<id>, 184718.mp3)
# while the side panel beside it showed the title. With a song playing, the next row must show the same library title.
dui_run(n --db "${db}" --ui desktop --backend mem --view nowplaying --canvas 1280x800 --clock fixed --stats
  --exec "QUEUE_ADD ${HERE}/../m3/lyrics/ambient.mod" --exec "QUEUE_ADD youtube:aaaaaaaaaaa" --exec "PLAY" --input "${WORK}/in.txt")
if(NOT "${n}" MATCHES "np_page_next \\[Chip Dream\\]\n")
  message(FATAL_ERROR "the Now Playing page's next queue row must show the library title, not the path's last part:\n${n}")
endif()
# I1522-YTNAME5: a source key never shows as a second line: the Queue page dump carries no raw youtube: key except the qpath debug row.
string(REGEX REPLACE "qpath [0-9]+ [^\n]*\n" "" q_visible "${q}")
if(q_visible MATCHES "youtube:aaaaaaaaaaa")
  message(FATAL_ERROR "a raw youtube: key is shown on the Queue page:\n${q_visible}")
endif()
