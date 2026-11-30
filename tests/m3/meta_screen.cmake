# T87 metadata-panel (plan 2026-10-25-m3-library.md, I185).
#   -DCLI=<selecta-cli> -DSELECTA=<exe> -DCAT=<catalogue.tsv> -DSQLITE3=<sqlite3 shell> -DKEYS=<keys>
#   -DGOLDEN=<screen golden> -DGOLDEN_LOCAL=<screen golden> -DWORK=<dir> -DCWD=<dir holding selecta-test.mod and selecta-test-mk.mod, copied into ${WORK}/songs>
# The catalogue is imported into a database file; sqlite3 then seeds what a HVSC sync and the genre step would have
# written for selecta-test.mod (STIL sticker, composer, release, year, genre, rating, two finished plays). The real
# selecta binary opens that file, plays the song and key i shows the panel. selecta-test-mk.mod has no catalogue data
# (its year is removed): its panel must show replayer metadata only, with no catalogue rows at all.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
# Private song directory: the browser lists the directory, so sharing build/.../songs with sibling tests (which leave
# a/, b/, c/, album.stamp, sd_*.wav there) made the golden depend on test order.
set(songs "${WORK}/songs")
file(MAKE_DIRECTORY "${songs}")
foreach(m selecta-test.mod selecta-test-mk.mod)
  file(COPY "${CWD}/${m}" DESTINATION "${songs}")
endforeach()
set(CWD "${songs}")
set(db "${WORK}/m.db")
execute_process(COMMAND "${CLI}" script "${SEL}" --catalogue "${CAT}" --db "${db}"
  WORKING_DIRECTORY "${CWD}" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "selecta-cli exited ${rc}\nstdout:\n${out}\nstderr:\n${err}")
endif()
string(CONCAT seed_sql "PRAGMA trusted_schema = 1; "
  "UPDATE songs SET album = 'Hardcore Heroes', year = 1994, genre = 'Electronic - Techno' WHERE key = 'local:selecta-test.mod'; "
  "INSERT INTO stickers(key, name, value) VALUES('local:selecta-test.mod', 'stil.comment', 'Rob''s title tune for the Elite conversion'); "
  "INSERT INTO stickers(key, name, value) VALUES('local:selecta-test.mod', 'stil.title', 'Elite Theme'), ('local:selecta-test.mod', 'stil.artist', 'Dave Lowe'); "
  "INSERT INTO song_composers(song_key, canon, display) VALUES('local:selecta-test.mod', 'lizardking', 'Lizardking'); "
  "INSERT INTO ratings(key, rating) VALUES('local:selecta-test.mod', 4); "
  "INSERT INTO history(key, played_at, skipped) VALUES('local:selecta-test.mod', 1, 0), ('local:selecta-test.mod', 2, 0), ('local:selecta-test.mod', 3, 1); "
  "UPDATE songs SET year = NULL WHERE key = 'local:selecta-test-mk.mod';")
execute_process(COMMAND "${SQLITE3}" "${db}" "${seed_sql}" RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "sqlite3 seed failed: ${err}")
endif()

function(run_panel song dump)
  execute_process(
    COMMAND "${SELECTA}" --output null --size 80x25 --start-dir "${CWD}" --db "${db}"
            --exec "OPEN ${song}" --keys "${KEYS}" --screen-dump "${WORK}/${dump}"
    WORKING_DIRECTORY "${CWD}" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "selecta exited ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  endif()
  set(panel_out "${out}" PARENT_SCOPE)
endfunction()

function(check_golden dump golden)
  file(READ "${WORK}/${dump}" screen)
  if(NOT EXISTS "${golden}")
    file(WRITE "${golden}" "${screen}")
    message(FATAL_ERROR "golden written; review it")
  endif()
  file(READ "${golden}" want)
  if(NOT screen STREQUAL want)
    message(FATAL_ERROR "screen differs from ${golden}\nexpected:\n${want}\ngot:\n${screen}")
  endif()
endfunction()

run_panel(selecta-test.mod full.txt)
if(NOT panel_out MATCHES "meta_panel panel_loads=1 meta_panel_rows=9")
  message(FATAL_ERROR "full song: want 'meta_panel panel_loads=1 meta_panel_rows=9' in:\n${panel_out}")
endif()
check_golden(full.txt "${GOLDEN}")

run_panel(selecta-test-mk.mod local.txt)
# The seed blanks this song's year, so the open writes its replayer metadata (meta fill rc 2) and panel_reload asks for
# a re-read. Before I1388 that wrote panel_state = NULL, which dropped the in-flight first answer unpublished (2 reads,
# panel_loads=1); since I1388 both answers publish (same 2 reads, panel_loads=2), or 1 when the fill lands before the
# first post. The shown rows must still be blanked only once.
if(NOT panel_out MATCHES "meta_panel panel_loads=[12] meta_panel_rows=0 panel_clears=1\n")
  message(FATAL_ERROR "local song: want 'meta_panel panel_loads=1|2 meta_panel_rows=0 panel_clears=1' in:\n${panel_out}")
endif()
check_golden(local.txt "${GOLDEN_LOCAL}")
# I1382a: Escape closes the info panel and the list is back.
set(KEYS_OPEN "${KEYS}")
set(KEYS "${KEYS_ESC}")
run_panel(selecta-test.mod esc.txt)
file(READ "${WORK}/esc.txt" esc_screen)
if(esc_screen MATCHES "│ Information" OR NOT esc_screen MATCHES "selecta-test-mk.mod")
  message(FATAL_ERROR "i then Escape: want the list back, got:\n${esc_screen}")
endif()
# I1388: a rating of the open song re-reads its panel without blanking the shown rows (marks went dark after a click).
execute_process(
  COMMAND "${SELECTA}" --output null --size 80x25 --start-dir "${CWD}" --db "${db}"
          --exec "OPEN selecta-test.mod" --exec "RATE 4" --keys "${KEYS_OPEN}"
  WORKING_DIRECTORY "${CWD}" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "selecta exited ${rc}\nstdout:\n${out}\nstderr:\n${err}")
endif()
if(NOT out MATCHES "meta_panel panel_loads=([0-9]+) meta_panel_rows=([0-9]+) panel_clears=1\n")
  message(FATAL_ERROR "RATE 4 on the open song: want panel_clears=1 (rows kept while re-read) in:\n${out}")
endif()
if(CMAKE_MATCH_1 LESS 2 OR CMAKE_MATCH_2 LESS 9)
  message(FATAL_ERROR "RATE 4: want the panel read again (panel_loads >= 2) with its rows (>= 9), got loads=${CMAKE_MATCH_1} rows=${CMAKE_MATCH_2}")
endif()
message(STATUS "meta_screen ok")
