# 8c4f dui-vote-hover-gap: the pointer between two rating marks still hovers one of them (the strip is split at the
# midpoints), so the preview does not flicker back to the stored rating in the gap; a click there rates. A local song needs
# no login, so its marks are live. -DSELECTA -DSONGS -DWORK
include("${CMAKE_CURRENT_LIST_DIR}/dui_run.cmake")
set(args --ui desktop --backend mem --view songs --canvas 1280x800 --clock fixed --stats
         --exec "QUEUE_ADD ${SONGS}/selecta-test.mod")
set(row "raterow n=[1-9][0-9]* locked=([01]) stars=([0-9]+) mark (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) step ([0-9]+) hot=(-?[0-9]+) clicks=([0-9]+) login_opens=[0-9]+") # CMake fills CMAKE_MATCH_0..9 only: login_opens is checked by a literal match

file(WRITE "${WORK}/gap-0.txt" "wait 1\n")
dui_run(o ${args} --input "${WORK}/gap-0.txt")
if(NOT o MATCHES "${row}")
  message(FATAL_ERROR "8c4f no raterow line for the queued local song\n${o}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "0")
  message(FATAL_ERROR "8c4f a local song's marks must not be locked\n${o}")
endif()
set(w ${CMAKE_MATCH_5})
set(step ${CMAKE_MATCH_7})
if(NOT step GREATER w)
  message(FATAL_ERROR "8c4f the marks have no gap (w=${w} step=${step}); the test needs one\n${o}")
endif()
# Halfway through the gap between mark 2 (index 1) and mark 3 (index 2).
math(EXPR gx "${CMAKE_MATCH_3} + ${step} + ${w} + (${step} - ${w}) / 2")
math(EXPR gy "${CMAKE_MATCH_4} + ${CMAKE_MATCH_6} / 2")

file(WRITE "${WORK}/gap-1.txt" "wait 1\nmove ${gx} ${gy}\nwait 1\n")
dui_run(o ${args} --input "${WORK}/gap-1.txt")
if(NOT o MATCHES "${row}" OR NOT CMAKE_MATCH_8 MATCHES "^[12]$")
  message(FATAL_ERROR "8c4f the pointer in the gap at ${gx},${gy} hovers no mark (hot=${CMAKE_MATCH_8}): the preview flickers\n${o}")
endif()

file(WRITE "${WORK}/gap-2.txt" "wait 1\nmove ${gx} ${gy}\nclick ${gx} ${gy}\nwait 2\n")
dui_run(o ${args} --input "${WORK}/gap-2.txt")
if(NOT o MATCHES "${row}" OR NOT CMAKE_MATCH_9 STREQUAL "1" OR NOT o MATCHES "raterow [^\n]* clicks=1 login_opens=0")
  message(FATAL_ERROR "8c4f a click in the gap did not rate (clicks=${CMAKE_MATCH_9}, want login_opens=0)\n${o}")
endif()
message(STATUS "vote_hover_gap_ok")
