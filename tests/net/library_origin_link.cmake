# Row I285n2g (design 2026-11-25-i285n2-merge-saved-row sections 6, 10): SOURCE_LINK <file key> <url> links a local row with its
# online row by sticker origin and the merge folds the online row into the file row (file wins); a URL of no online site answers
# link_failed and changes nothing; SOURCE_UNLINK drops the sticker and the cached meta key. Hermetic: no network, temp db.
# -DCLI=<selecta-cli> -DWORK=<scratch dir> -DSQLITE3=<sqlite3 shell>
set(dir "${WORK}/origin-link")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")
# the file exists: a saved row whose file is gone re-keys to its origin on the merge (I285n2j) and would drop the link
file(WRITE "${dir}/lib/my tune.mod" "M.K.")
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(db "${dir}/a.db")
set(online "youtube:aaaaaaaaaaa")
set(fkey "local:${dir}/lib/my tune.mod")

function(sql out stmt)
  execute_process(COMMAND "${SQLITE3}" -cmd "PRAGMA trusted_schema=1" "${db}" "${stmt}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I285n2g: sqlite3 '${stmt}' failed rc=${rc}\n${o}${e}")
  endif()
  string(STRIP "${o}" o)
  set(${out} "${o}" PARENT_SCOPE)
endfunction()

function(expect what got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "I285n2g: ${what}: got '${got}', want '${want}'")
  endif()
endfunction()

function(run_script text)
  file(WRITE "${dir}/s.sel" "${text}")
  execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  message(STATUS "${o}${e}")
  if("${o}${e}" MATCHES "library_busy|library_failed")
    message(FATAL_ERROR "I285n2g: the run reported an error\n${o}${e}")
  endif()
  set(run_out "${o}${e}" PARENT_SCOPE)
endfunction()

# the db exists after an empty run; a local row and an online row rated 2 with one play, a stale cached meta key on the file
run_script("@sleep 300\n")
sql(x "INSERT INTO songs(key,source,path) VALUES('${fkey}','local','${dir}/lib/my tune.mod');
       INSERT INTO songs(key,source,path) VALUES('${online}','online','${online}');
       INSERT INTO ratings(key,rating) VALUES('${online}',2);
       INSERT INTO history(key,played_at) VALUES('${online}',1);
       INSERT OR REPLACE INTO song_meta_key(key,meta_key,route) VALUES('${fkey}','${fkey}',0);")

# a URL of no online site: link_failed, nothing linked
run_script("SOURCE_LINK \"${fkey}\" https://example.com/x\nSOURCE_LINK \"${fkey}\" radio:foo\nSTATUS\n")
string(REGEX MATCHALL "ERROR link_failed" fails "${run_out}")
list(LENGTH fails nf)
expect("link_failed answers" "${nf}" "2")
sql(n "SELECT count(*) FROM stickers WHERE key='${fkey}' AND name='origin'")
expect("sticker after a bad URL" "${n}" "0")
sql(n "SELECT count(*) FROM songs WHERE key='${online}'")
expect("online row after a bad URL" "${n}" "1")

# the link: sticker set, online row merged into the file row, cached meta key dropped
run_script("SOURCE_LINK \"${fkey}\" https://www.youtube.com/watch?v=aaaaaaaaaaa\nSTATUS\n")
if(NOT run_out MATCHES "saved_merged local:" OR NOT run_out MATCHES "linked local:")
  message(FATAL_ERROR "I285n2g: no saved_merged / linked log line")
endif()
sql(o "SELECT value FROM stickers WHERE key='${fkey}' AND name='origin'")
expect("origin sticker" "${o}" "${online}")
sql(n "SELECT count(*) FROM songs WHERE key='${online}'")
expect("online songs row left" "${n}" "0")
sql(n "SELECT count(*) FROM songs WHERE key='${fkey}'")
expect("file songs row" "${n}" "1")
sql(r "SELECT rating FROM ratings WHERE key='${fkey}'")
expect("rating moved" "${r}" "2")
sql(h "SELECT count(*) FROM history WHERE key='${fkey}'")
expect("play moved" "${h}" "1")
sql(n "SELECT count(*) FROM song_meta_key WHERE key='${fkey}' AND route=0")
expect("stale meta key after link" "${n}" "0")

# the unlink: sticker and cached meta key gone, the row and its data stay
sql(x "INSERT OR REPLACE INTO song_meta_key(key,meta_key,route) VALUES('${fkey}','${online}',0);")
run_script("SOURCE_UNLINK \"${fkey}\"\nSTATUS\n")
sql(n "SELECT count(*) FROM stickers WHERE key='${fkey}' AND name='origin'")
expect("sticker after unlink" "${n}" "0")
sql(n "SELECT count(*) FROM song_meta_key WHERE key='${fkey}' AND meta_key='${online}'")
expect("origin meta key after unlink" "${n}" "0")
sql(r "SELECT rating FROM ratings WHERE key='${fkey}'")
expect("rating after unlink" "${r}" "2")

message("library_origin_link_ok")
