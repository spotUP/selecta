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

# I285k step 2: a playlist hit from the playlists-filter search is opened (Enter): the engine expands it through yt-dlp into a
# Selecta playlist of the 3 tracks (named after the hit) and starts it. Music search on for this part, curl answers the hit.
unset(ENV{SELECTA_YTMUSIC})
file(WRITE "${dir}/ytm-pl.json" "{\"contents\":[{\"musicResponsiveListItemRenderer\":{\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"VLPLabc_123-x\"}},\"flexColumns\":[{\"a\":{\"text\":{\"runs\":[{\"text\":\"Chip Mix\"}]}}},{\"a\":{\"text\":{\"runs\":[{\"text\":\"Curator\"}]}}}],\"menu\":{}}}]}")
file(WRITE "${dir}/ytm.json" "{\"contents\":[{\"musicResponsiveListItemRenderer\":{\"overlay\":{\"videoId\":\"mmmmmmmmmmm\"},\"flexColumns\":[{\"a\":{\"text\":{\"runs\":[{\"text\":\"Song One\"}]}}},{\"a\":{\"text\":{\"runs\":[{\"text\":\"Artist One\"}]}}}],\"menu\":{}}}]}")
file(WRITE "${dir}/bin/curl" "#!/bin/sh
case \" $* \" in *EgeKAQQ*) exec cat \"${dir}/ytm-pl.json\";; esac
exec cat \"${dir}/ytm.json\"
")
file(REMOVE "${dir}/argv.log")
file(WRITE "${dir}/e.sel" "SOURCE_SEARCH youtube chipmix\n@search_wait\nOPEN youtube:PLabc_123-x\n@sleep 1500\n@folder_tree\n@queue\n")
execute_process(COMMAND "${CLI}" script "${dir}/e.sel" --db "${dir}/ex.db"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
message(STATUS "${raw}")
if(NOT raw MATCHES "Chip Mix")
  message(FATAL_ERROR "I285k step 2: no playlist named after the hit\n${raw}")
endif()
if(NOT raw MATCHES "QUEUE[^\n]*ids=[0-9]+,[0-9]+,[0-9]+(\n|$)")
  message(FATAL_ERROR "I285k step 2: the expanded playlist is not 3 queued tracks\n${raw}")
endif()
file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_playlist_ok")
