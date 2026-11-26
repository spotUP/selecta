# Row I285n2l (design 2026-11-25-i285n2-merge-saved-row D6a): a library opened once after the backfill shipped links every local file
# named `<11-char id>.<ext>` whose `youtube:<id>` row exists by sticker origin and merges the online row into it (file wins). A file
# with no online row and a name that is no id get no sticker. The pass runs once: meta origin_backfill set, a later online row with a
# matching file stays apart. Hermetic: no network, temp db.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/origin-backfill")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/save")
file(WRITE "${dir}/save/aaaaaaaaaaa.m4a" "x")
file(WRITE "${dir}/save/bbbbbbbbbbb.m4a" "x")
file(WRITE "${dir}/save/my tune.mod" "M.K.")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(db "${dir}/a.db")
set(fa "local:${dir}/save/aaaaaaaaaaa.m4a")
set(fb "local:${dir}/save/bbbbbbbbbbb.m4a")
set(fc "local:${dir}/save/my tune.mod")

function(sql out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${db}" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2l: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(expect what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "I285n2l: ${what}: got '${got}', want '${want}'")
  endif()
endfunction()

function(run_script text)
  file(WRITE "${dir}/s.sel" "${text}")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  message(STATUS "${o}${e}")
  if("${o}${e}" MATCHES "library_busy|library_failed")
    message(FATAL_ERROR "I285n2l: the run reported an error\n${o}${e}")
  endif()
endfunction()

# a fresh db runs the pass at its first open and marks it done
run_script("@sleep 300\n")
sql(f "SELECT value FROM meta WHERE key='origin_backfill'")
expect("flag on a fresh db" "${f}" "1")

# a db from before the backfill: three saved-looking local rows, one online row rated 3 with one play; the file row of `a` is rated 5
sql(x "INSERT INTO songs(key,source,path) VALUES('${fa}','local','${dir}/save/aaaaaaaaaaa.m4a');
       INSERT INTO songs(key,source,path) VALUES('${fb}','local','${dir}/save/bbbbbbbbbbb.m4a');
       INSERT INTO songs(key,source,path) VALUES('${fc}','local','${dir}/save/my tune.mod');
       INSERT INTO songs(key,source,path) VALUES('youtube:aaaaaaaaaaa','online','youtube:aaaaaaaaaaa');
       INSERT INTO ratings(key,rating) VALUES('youtube:aaaaaaaaaaa',3);
       INSERT INTO ratings(key,rating) VALUES('${fa}',5);
       INSERT INTO history(key,played_at) VALUES('youtube:aaaaaaaaaaa',1);
       DELETE FROM meta WHERE key='origin_backfill';")

# the next open backfills and merges
run_script("@sleep 300\n")
sql(o "SELECT value FROM stickers WHERE key='${fa}' AND name='origin'")
expect("origin sticker of the saved file" "${o}" "youtube:aaaaaaaaaaa")
sql(n "SELECT count(*) FROM songs WHERE key='youtube:aaaaaaaaaaa'")
expect("online row left after the backfill" "${n}" "0")
sql(r "SELECT rating FROM ratings WHERE key='${fa}'")
expect("file rating wins" "${r}" "5")
sql(h "SELECT count(*) FROM history WHERE key='${fa}'")
expect("online play moved" "${h}" "1")
sql(n "SELECT count(*) FROM stickers WHERE key IN ('${fb}','${fc}') AND name='origin'")
expect("stickers without an online row or an id name" "${n}" "0")
sql(f "SELECT value FROM meta WHERE key='origin_backfill'")
expect("flag after the backfill" "${f}" "1")

# once only: an online row that appears later with a matching file name stays apart
sql(x "INSERT INTO songs(key,source,path) VALUES('youtube:bbbbbbbbbbb','online','youtube:bbbbbbbbbbb');")
run_script("@sleep 300\n")
sql(n "SELECT count(*) FROM stickers WHERE key='${fb}' AND name='origin'")
expect("sticker after a second open" "${n}" "0")
sql(n "SELECT count(*) FROM songs WHERE key='youtube:bbbbbbbbbbb'")
expect("later online row" "${n}" "1")

message(STATUS "library_origin_backfill_ok")
