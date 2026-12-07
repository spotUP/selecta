# PLAYLIST-NEW-NAME-8C4F dui-playlist-name-dialog (Johan 2026-12-07): New Playlist asks the name in a dialog before anything is
# made. The sidebar header plus opens it (the same dialog the Playlists page button and Add to Playlist > New Playlist use);
# typing a name and Enter creates a playlist with that name; Escape creates none; an empty name leaves Create disabled.
#   -DSELECTA -DWORK
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(db "${WORK}/lib.db")
set(args --ui desktop --backend mem --view home --canvas 1280x800 --clock fixed --stats --db "${db}")

file(WRITE "${WORK}/pn-0.txt" "wait 1\n")
dui_run(o ${args} --input "${WORK}/pn-0.txt")
if(NOT o MATCHES "sidehdr plus [^\n]*rect (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+)")
  message(FATAL_ERROR "no sidebar header plus line\n${o}")
endif()
math(EXPR px "${CMAKE_MATCH_1} + ${CMAKE_MATCH_3} / 2")
math(EXPR py "${CMAKE_MATCH_2} + ${CMAKE_MATCH_4} / 2")
if(o MATCHES "kind=3 [^\n]*Road")
  message(FATAL_ERROR "fresh library already holds the test playlist\n${o}")
endif()
set(open "wait 1\nmove ${px} ${py}\nclick ${px} ${py}\nwait 2\n")

# Cancel: the plus opens the dialog (open=8, nothing sent yet); Escape closes it and creates no playlist.
file(WRITE "${WORK}/pn-1.txt" "${open}key R\nkey o\nkey a\nkey d\nkey escape\nwait 10\n")
dui_run(o ${args} --input "${WORK}/pn-1.txt")
if(NOT o MATCHES "dialog quits=[0-9]+ open=0 opens=1 confirms=0 cancels=1 ")
  message(FATAL_ERROR "Escape did not cancel the New Playlist dialog\n${o}")
endif()
if(o MATCHES "sidelib_row [^\n]*kind=3 ")
  message(FATAL_ERROR "Cancel created a playlist\n${o}")
endif()

# Empty name: Enter keeps the dialog open (Create disabled).
file(WRITE "${WORK}/pn-2.txt" "${open}key enter\nwait 2\n")
dui_run(o ${args} --input "${WORK}/pn-2.txt")
if(NOT o MATCHES "dialog quits=[0-9]+ open=8 opens=1 confirms=0 cancels=0 " OR NOT o MATCHES "plname len=0 name= create=")
  message(FATAL_ERROR "an empty name was accepted or the dialog did not open\n${o}")
endif()

# Create: type a name, Enter makes a playlist with that name; the sidebar lists it.
file(WRITE "${WORK}/pn-3.txt" "${open}key R\nkey o\nkey a\nkey d\nkey space\nkey T\nkey r\nkey i\nkey p\nkey enter\nwait 30\n")
dui_run(o ${args} --input "${WORK}/pn-3.txt")
if(NOT o MATCHES "dialog quits=[0-9]+ open=0 opens=1 confirms=1 cancels=0 ")
  message(FATAL_ERROR "Enter did not confirm the New Playlist dialog\n${o}")
endif()
if(NOT o MATCHES "sidelib_row [^\n]*kind=3 Road Trip\n")
  message(FATAL_ERROR "no playlist named Road Trip after Create\n${o}")
endif()
