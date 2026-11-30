# 8c4f dui-vote-loggedout: logged out, the rating marks of a DEViLBOX-shared song (modland) draw disabled and a click on
# them opens the login at once; a local file's marks lock too (8c4f live fail). No RATE is sent, so no rating is stored or drawn and the rate click count stays 0.
# dui_run gives each run a fresh config dir, so the app starts logged out. -DSELECTA -DSONGS -DWORK
include("${CMAKE_CURRENT_LIST_DIR}/dui_run.cmake")
set(args --ui desktop --backend mem --view songs --canvas 1280x800 --clock fixed --stats
         --exec "QUEUE_ADD modland:Protracker/test/play1.mod")
set(row "raterow n=[1-9][0-9]* locked=([01]) stars=([0-9]+) mark (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) step ([0-9]+) hot=(-?[0-9]+) clicks=([0-9]+) login_opens=[0-9]+") # CMake fills CMAKE_MATCH_0..9 only: login_opens is checked by a literal match

file(WRITE "${WORK}/vote-0.txt" "wait 1\n")
dui_run(o ${args} --input "${WORK}/vote-0.txt")
if(NOT o MATCHES "${row}")
  message(FATAL_ERROR "8c4f no raterow line for the queued modland song\n${o}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "1" OR NOT CMAKE_MATCH_2 STREQUAL "0")
  message(FATAL_ERROR "8c4f logged out, the modland row's marks must be locked with no stars (locked=${CMAKE_MATCH_1} stars=${CMAKE_MATCH_2})\n${o}")
endif()
math(EXPR cx "${CMAKE_MATCH_3} + 2 * ${CMAKE_MATCH_7} + ${CMAKE_MATCH_5} / 2")
math(EXPR cy "${CMAKE_MATCH_4} + ${CMAKE_MATCH_6} / 2")

file(WRITE "${WORK}/vote-1.txt" "wait 1\nmove ${cx} ${cy}\nclick ${cx} ${cy}\nwait 2\n")
dui_run(o ${args} --input "${WORK}/vote-1.txt")
if(NOT o MATCHES "${row}")
  message(FATAL_ERROR "8c4f no raterow line after the click\n${o}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "1" OR NOT CMAKE_MATCH_2 STREQUAL "0" OR NOT CMAKE_MATCH_9 STREQUAL "0" OR NOT o MATCHES "raterow [^\n]* clicks=0 login_opens=1")
  message(FATAL_ERROR "8c4f a click on a locked mark must open the login and store nothing (locked=${CMAKE_MATCH_1} stars=${CMAKE_MATCH_2} clicks=${CMAKE_MATCH_9}, want login_opens=1)\n${o}")
endif()
if(NOT o MATCHES "account user= open=1 ")
  message(FATAL_ERROR "8c4f the click on a locked mark did not open the account dialog\n${o}")
endif()
# 8c4f live fail: Johan voted logged out on a local mp3; the lock covered DEViLBOX-shared (remote) songs only. A local file
# must lock the same way.
configure_file("${SONGS}/selecta-test.mod" "${WORK}/local.mod" COPYONLY)
dui_run(o --ui desktop --backend mem --view songs --canvas 1280x800 --clock fixed --stats --exec "QUEUE_ADD ${WORK}/local.mod"
        --input "${WORK}/vote-0.txt")
if(NOT o MATCHES "${row}")
  message(FATAL_ERROR "8c4f no raterow line for the queued local song\n${o}")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "1")
  message(FATAL_ERROR "8c4f logged out, a local song's marks must be locked too (locked=${CMAKE_MATCH_1})\n${o}")
endif()
message(STATUS "vote_loggedout_ok")
