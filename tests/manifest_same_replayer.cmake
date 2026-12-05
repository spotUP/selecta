# I1541b: a song renders with the same replayer through the lazy manifest as with every module loaded up front
# (SELECTA_NO_MANIFEST=1). The last stdout line names the replayer kind's counters (replayer=<id> ... for render
# players, ticks/voice_ops for voice players), so equal last lines mean the same player played. -DCLI -DSONG -DOUT
foreach(_mode manifest none)
  set(_env "")
  if(_mode STREQUAL "none")
    set(_env SELECTA_NO_MANIFEST=1)
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env ${_env}
    "${CLI}" render "${SONG}" --output "${OUT}-${_mode}.wav" --seconds 1
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "render (${_mode}) failed (${_rc}): ${_err}")
  endif()
  string(STRIP "${_out}" _out)
  string(REGEX REPLACE "^.*\n" "" _last_${_mode} "${_out}")
endforeach()
if(NOT _last_manifest STREQUAL _last_none)
  message(FATAL_ERROR "manifest picked another replayer: '${_last_manifest}' vs no manifest '${_last_none}'")
endif()
message(STATUS "manifest_same_replayer_ok ${_last_manifest}")
