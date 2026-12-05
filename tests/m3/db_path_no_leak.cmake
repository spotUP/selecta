# RADIO-UNDER-SOURCE-8C4F db-path-no-leak: a run given --db never opens the default library.db.
#   -DSELECTA=<exe> -DWORK=<dir>
# HOME and XDG_CONFIG_HOME point into WORK, where a sentinel file sits at the default path (.config/selecta/library.db).
# Case 1: --db <file> creates that file and leaves the sentinel byte for byte and mtime unchanged.
# Case 2: "--db=<file>" (one argument, which option() cannot read) is refused, and the sentinel is still unchanged.
file(REMOVE_RECURSE "${WORK}")
set(home "${WORK}/home")
set(sentinel "${home}/.config/selecta/library.db")
file(MAKE_DIRECTORY "${home}/.config/selecta" "${WORK}/cfg")
file(WRITE "${sentinel}" "planted sentinel, not a database\n")
file(WRITE "${WORK}/q.keys" "wait 100\n")
file(SIZE "${sentinel}" size0)
file(TIMESTAMP "${sentinel}" mtime0 "%s" UTC)
file(SHA256 "${sentinel}" sum0)

function(check_sentinel what)
  file(SIZE "${sentinel}" s)
  file(TIMESTAMP "${sentinel}" m "%s" UTC)
  file(SHA256 "${sentinel}" h)
  if(NOT s EQUAL size0 OR NOT m STREQUAL mtime0 OR NOT h STREQUAL sum0)
    message(FATAL_ERROR "${what}: the default library.db was touched (size ${size0}->${s}, mtime ${mtime0}->${m})")
  endif()
endfunction()

function(run_selecta out_rc)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "HOME=${home}" "XDG_CONFIG_HOME=${home}/.config"
                    "${SELECTA}" --output null --size 80x25 --config-dir "${WORK}/cfg" ${ARGN}
                    --keys "${WORK}/q.keys" --screen-dump "${WORK}/s.txt"
    WORKING_DIRECTORY "${WORK}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  set(${out_rc} "${rc}" PARENT_SCOPE)
  set(run_err "${e}" PARENT_SCOPE)
endfunction()

run_selecta(rc --db "${WORK}/own.db")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "case 1: selecta exited ${rc}\n${run_err}")
endif()
if(NOT EXISTS "${WORK}/own.db")
  message(FATAL_ERROR "case 1: the --db file was not created")
endif()
check_sentinel("case 1 (--db <file>)")

run_selecta(rc "--db=${WORK}/eq.db")
if(rc EQUAL 0)
  message(FATAL_ERROR "case 2: --db=<file> was accepted")
endif()
check_sentinel("case 2 (--db=<file>)")

file(REMOVE_RECURSE "${WORK}")
message("db_path_no_leak ok")
