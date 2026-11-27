# Row I1521b: `selecta-cli library sync amp|modulespl|turran <url>` over the uhc.megaburken.net fixtures: the whole UHC index
# (routes.json maps the empty-searchwords query to the search fixtures) and a cut Turran filelist.zip (2 music rows of 4 lines,
# see fixtures/PROVENANCE.md). A second sync with the same --now is fresh (under a day) and writes nothing.
# -DCLI=<selecta-cli> -DWORK=<fixture work dir> -DFIXDIR=<tests/net/fixtures>
file(READ "${WORK}/port" port)
string(STRIP "${port}" port)
set(fx "http://127.0.0.1:${port}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
set(ENV{SELECTA_NET_MAP} "uhc.megaburken.net=${fx},fixture.test=${fx}")
set(cache "${WORK}/i1521b-cache")
file(REMOVE_RECURSE "${cache}")
set(ENV{SELECTA_CACHE_DIR} "${cache}")
set(db "${WORK}/i1521b.db")
file(REMOVE "${db}")

function(sync_rows src url want)
  execute_process(COMMAND "${CLI}" library sync --db "${db}" --now 1792756800 ${src} ${url}
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc)
  set(raw "${o}${e}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "I1521b ${src}: exit ${rc}\n${raw}")
  endif()
  if(raw MATCHES "(^|[ \n])listing_rows=([^ \n]*)")
    set(got "${CMAKE_MATCH_2}")
  else()
    set(got "0")
  endif()
  if(NOT got STREQUAL "${want}")
    message(FATAL_ERROR "I1521b ${src}: listing_rows got '${got}', want '${want}'\n${raw}")
  endif()
endfunction()

# AMP: 5 fixture rows, 4 kept; the AON. row has no player (sel_amp_row drops it, same count as amp_row_test).
set(want_amp 4)
file(READ "${FIXDIR}/uhc.megaburken.net/modulessearch_chip.json" mpl_text)
string(REGEX MATCHALL "\"filename\"" mpl_rows "${mpl_text}")
list(LENGTH mpl_rows want_mpl)

execute_process(COMMAND "${CLI}" fetch http://fixture.test/__fixture/reset --method POST OUTPUT_VARIABLE o)
# SYNC-AGAIN-D4F7: every UI sends the site home as the sync argument; the index must still come from UHC (the env points
# it at the fixture), not amp.dascene.net / www.modules.pl (refused here by SELECTA_NET_ALLOW, as the old code did).
set(ENV{SELECTA_AMP_UHC} "http://uhc.megaburken.net")
set(ENV{SELECTA_MODULESPL_UHC} "http://uhc.megaburken.net")
sync_rows(amp https://amp.dascene.net ${want_amp})
sync_rows(modulespl https://www.modules.pl ${want_mpl})
sync_rows(turran http://uhc.megaburken.net/turran 2)
sync_rows(amp https://amp.dascene.net 0)
message(STATUS "uhc_sync_ok amp=${want_amp} modulespl=${want_mpl} turran=2")
