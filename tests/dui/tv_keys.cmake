# dui-tv-keys (I1522 T20c/d, design 2026-11-25-i1522-tv-ui.md section 8.1: "keys 1-6 pick scenes, Esc exits").
#   -DSELECTA -DWORK
#   T20d violated invariant: Command-0 (C-0, action tv_mode) did nothing because the zoom keys ate every Ctrl/Command+0
#   before the keymap; now key ctrl+0 turns TV mode on (tv mode=1, visual layout).
#   T20c violated invariant: Escape in TV mode must leave TV mode and nothing else: tv mode=0, the stored layout back, no
#   quit question opened and no quit. TV mode is left at once, not only on the pref echo.
get_filename_component(HERE "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
include("${HERE}/dui_run.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(run outvar input)
  file(REMOVE_RECURSE "${WORK}/cfg")
  file(WRITE "${WORK}/in.txt" "${input}")
  dui_run(o --ui desktop --backend mem --canvas 900x600 --clock fixed --stats --input "${WORK}/in.txt")
  set(${outvar} "${o}" PARENT_SCOPE)
endfunction()

function(expect out pattern what)
  if(NOT "${out}" MATCHES "${pattern}")
    message(FATAL_ERROR "${what}: no match for ${pattern} in:\n${out}")
  endif()
endfunction()

# 1. Command-0 turns TV mode on; the zoom stays at 100.
run(a "wait 1\nkey ctrl+0\nwait 200\n")
expect("${a}" "tv mode=1 scene=[0-9]+ visual=1" "ctrl+0 turns TV mode on")
expect("${a}" "ui_zoom=100[ \n]" "ctrl+0 leaves the zoom alone")

# 2. Escape in TV mode leaves it; no quit question, no quit.
run(b "wait 1\nexec PREF_SET tv.mode on\nwait 200\nkey escape\nwait 200\n")
expect("${b}" "tv mode=0 scene=[0-9]+ visual=0" "Escape leaves TV mode")
expect("${b}" "dialog quits=0 open=0 opens=0 " "Escape in TV mode asks nothing")

# 3. Escape leaves at once: the second Escape is the normal root Escape (the quit question, not a quit), never swallowed by TV.
run(c "wait 1\nkey ctrl+0\nwait 200\nkey escape\nkey escape\n")
expect("${c}" "tv mode=0 " "first Escape leaves TV mode")
expect("${c}" "dialog quits=0 open=4 opens=1 " "second Escape reaches the quit question only")

# LOOK6: Tab is the next scene, Shift-Tab the previous one, both wrap (6 scenes).
run(e "wait 1\nexec PREF_SET tv.mode on\nwait 200\nkey 1\nkey tab\nwait 200\n")
expect("${e}" "tv mode=1 scene=1 " "Tab steps to the next scene")
run(g "wait 1\nexec PREF_SET tv.mode on\nwait 200\nkey 1\nkey shift+tab\nwait 200\n")
expect("${g}" "tv mode=1 scene=5 " "Shift-Tab wraps to the last scene")
run(h "wait 1\nexec PREF_SET tv.mode on\nwait 200\nkey 6\nkey tab\nwait 200\n")
expect("${h}" "tv mode=1 scene=0 " "Tab wraps from the last scene to the first")
message(STATUS "tv_keys_ok")
