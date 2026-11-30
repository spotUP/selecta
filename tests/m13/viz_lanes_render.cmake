# 8c4f: the Voice Lanes note feed for RENDER-kind replayers. The plain M.K. module plays through libopenmpt
# (no engine mixer); its RP_VIZ_NOTES hook must give 4 voices and sounding notes, else the TV strip's lanes are empty.
# Silent: --output null. Variables: CLI MOD DUMP
get_filename_component(dump_dir "${DUMP}" DIRECTORY)
file(MAKE_DIRECTORY "${dump_dir}")
execute_process(
  COMMAND "${CLI}" render "${MOD}" --output null --seconds 4 --viz-dump "${DUMP}"
  OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "render exited ${rc}\nstdout:\n${out}\nstderr:\n${err}")
endif()
if(NOT out MATCHES "replayer=openmpt")
  message(FATAL_ERROR "expected the openmpt replayer, got:\n${out}")
endif()
if(NOT out MATCHES "viz_voices=([0-9]+) viz_dots=([0-9]+)")
  message(FATAL_ERROR "no viz_voices line:\n${out}")
endif()
set(voices "${CMAKE_MATCH_1}")
set(dots "${CMAKE_MATCH_2}")
if(NOT voices EQUAL 4 OR dots EQUAL 0)
  message(FATAL_ERROR "voice lanes feed empty: voices=${voices} (want 4) dots=${dots} (want > 0)")
endif()
message(STATUS "voices=${voices} dots=${dots}")
