# Row I285k step 1: a pasted playlist URL through SOURCE_SEARCH youtube lists the playlist's tracks (fake yt-dlp, no network):
#  3 entries = 3 rows, the helper gets the canonical playlist URL as ONE argument, music search is off (SELECTA_YTMUSIC=0).
# -DCLI=<selecta-cli> -DWORK=<scratch dir>
set(dir "${WORK}/yt-playlist")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \" $* \" in *\" -o - \"*) exit 1;; esac
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Track A\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Track B\",\"channel\":\"ch_two\"},{\"id\":\"ccccccccccc\",\"title\":\"Track C\"}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
file(WRITE "${dir}/bin/curl" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/curl.log\"; done
[ -f \"${dir}/ytm.json\" ] && exec cat \"${dir}/ytm.json\"
exit 22
")
file(CHMOD "${dir}/bin/curl" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # hermetic: no real Homebrew yt-dlp
set(ENV{SELECTA_YTMUSIC} "0")
set(db "${dir}/pl.db")
set(ENV{PATH} "${dir}/bin:$ENV{PATH}")
foreach(link "https://www.youtube.com/playlist?list=PLabc_123-x" "https://youtu.be/ddddddddddd?si=x&list=PLabc_123-x")
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/p.sel" "SOURCE_SEARCH youtube \"${link}\"\n@search_wait\n@source_search\n")
  execute_process(COMMAND "${CLI}" script "${dir}/p.sel" --db "${db}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  set(raw "${o}${e}")
  message(STATUS "${raw}")
  foreach(id aaaaaaaaaaa bbbbbbbbbbb ccccccccccc)
    if(NOT raw MATCHES "youtube:${id}")
      message(FATAL_ERROR "I285k: no row ${id} for ${link}\n${raw}")
    endif()
  endforeach()
  if(NOT raw MATCHES "search_done[^\n]*3")
    message(FATAL_ERROR "I285k: done count is not 3\n${raw}")
  endif()
  file(READ "${dir}/argv.log" argv)
  if(NOT argv MATCHES "--flat-playlist\nhttps://www.youtube.com/playlist\\?list=PLabc_123-x\n")
    message(FATAL_ERROR "I285k: helper argv\n${argv}")
  endif()
endforeach()
file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_playlist_ok")
