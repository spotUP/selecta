# Row I285a: SOURCE_SEARCH youtube through a fake yt-dlp first on PATH (no network):
#  1. the engine command asks the plugin, which runs `yt-dlp --dump-single-json --flat-playlist ytsearch25:<query>` (argv log);
#     the answer has 3 entries, one a channel (id not 11 characters) = 2 rows (key youtube:<id>) and a done event with 2;
#  2. sentinel SOURCESEARCH runs>=1; a query with a quote reaches the helper as ONE argument;
#  3. no yt-dlp on PATH: search_failed.
# -DCLI=<selecta-cli> -DWORK=<scratch dir>
set(dir "${WORK}/yt-search")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin")
file(WRITE "${dir}/bin/yt-dlp" "#!/bin/sh
for a in \"$@\"; do printf '%s\\n' \"$a\" >> \"${dir}/argv.log\"; done
case \" $* \" in *\" -g \"*) echo http://127.0.0.1:9/x.webm; exit 0;; esac
echo '{\"entries\":[{\"id\":\"aaaaaaaaaaa\",\"title\":\"Chip Dream\",\"uploader\":\"up_one\",\"duration\":10},{\"id\":\"UCchannel\",\"title\":\"A channel\"},{\"id\":\"bbbbbbbbbbb\",\"title\":\"Second\",\"uploader\":null,\"channel\":\"ch_two\"}]}'
")
file(CHMOD "${dir}/bin/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{SELECTA_CACHE_DIR} "${dir}/cache")
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/none") # hermetic: no real Homebrew yt-dlp
set(db "${dir}/search.db")

function(need what text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "I285a ${what}: no match for '${pattern}'\n${text}")
  endif()
endfunction()

set(realpath "$ENV{PATH}")
set(ENV{PATH} "${dir}/bin:${realpath}")
file(WRITE "${dir}/s.sel" "SOURCE_SEARCH youtube \"it's chip\"\n@search_wait\n@source_search\n@source_stats youtube\n")
execute_process(COMMAND "${CLI}" script "${dir}/s.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
set(raw "${o}${e}")
message(STATUS "${raw}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "I285a: script rc=${rc}\n${raw}")
endif()
need("sentinel: the search ran" "${raw}" "SOURCESEARCH runs=[1-9]")
need("row one" "${raw}" "youtube:aaaaaaaaaaa")
need("row two" "${raw}" "youtube:bbbbbbbbbbb")
need("done with the filtered count" "${raw}" "search_done[^\n]*2")
if(raw MATCHES "UCchannel")
  message(FATAL_ERROR "I285a: a non-video entry became a row\n${raw}")
endif()
need("helper counter and state" "${raw}" "SOURCESTATS youtube known=1 helper_runs=1 state=ok")
file(READ "${dir}/argv.log" argv)
need("helper command" "${argv}" "--dump-single-json\n--flat-playlist\nytsearch25:it's chip\n")

# I285b: OPEN of a pasted youtube.com / youtu.be link resolves through the helper (-g, the id), counted by STREAMSOURCE; the
# stream itself (a dead local port) fails after the resolve, which is not what this row checks.
foreach(link "https://www.youtube.com/watch?v=ccccccccccc&t=5" "https://youtu.be/ddddddddddd?si=x" "https://music.youtube.com/watch?v=eeeeeeeeeee")
  file(REMOVE "${dir}/argv.log")
  file(WRITE "${dir}/o.sel" "OPEN ${link}\n@sleep 300\n@stream_source\n@source_stats youtube\n")
  execute_process(COMMAND "${CLI}" script "${dir}/o.sel" --db "${db}"
    OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
  need("resolve ran for ${link}" "${o}${e}" "STREAMSOURCE resolves=1")
  need("helper runs counted" "${o}${e}" "SOURCESTATS youtube known=1 helper_runs=1 ")
  file(READ "${dir}/argv.log" argv)
  need("resolve argv" "${argv}" "-g\n--no-playlist\n[c-e]+\n")
endforeach()

# I285e: a resolved googlevideo URL is 1000-1300 characters; the engine must request it whole (a cut URL answered HTTP 403).
# A local server logs the length of the request target; the fake helper's -g answer is a 1300 character URL to it.
file(WRITE "${dir}/srv.py" "import http.server, sys
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        open(sys.argv[2], 'a').write('len=%d\\n' % len(self.path))
        self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers()
    def log_message(self, *a): pass
s = http.server.HTTPServer(('127.0.0.1', 0), H)
open(sys.argv[1], 'w').write(str(s.server_address[1]))
s.serve_forever()
")
execute_process(COMMAND sh -c "python3 -I '${dir}/srv.py' '${dir}/port' '${dir}/req.log' >/dev/null 2>&1 & echo $! > '${dir}/srv.pid'")
foreach(i RANGE 50)
  if(EXISTS "${dir}/port")
    file(READ "${dir}/port" lp)
    if(NOT lp STREQUAL "")
      break()
    endif()
  endif()
  execute_process(COMMAND sleep 0.1)
endforeach()
string(REPEAT "a" 1300 longq)
file(MAKE_DIRECTORY "${dir}/bin2")
file(WRITE "${dir}/bin2/yt-dlp" "#!/bin/sh
case \" $* \" in *\" -g \"*) echo 'http://127.0.0.1:${lp}/x.webm?s=${longq}'; exit 0;; esac
exit 1
")
file(CHMOD "${dir}/bin2/yt-dlp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(ENV{PATH} "${dir}/bin2:${realpath}")
set(ENV{SELECTA_NET_ALLOW} "127.0.0.1")
file(WRITE "${dir}/l.sel" "OPEN https://youtu.be/fffffffffff\n@sleep 800\n")
execute_process(COMMAND "${CLI}" script "${dir}/l.sel" --db "${db}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
file(READ "${dir}/srv.pid" spid)
string(STRIP "${spid}" spid)
execute_process(COMMAND kill ${spid})
if(EXISTS "${dir}/req.log")
  file(READ "${dir}/req.log" reqlog)
endif()
need("the long URL reached the server whole" "${reqlog}" "len=13[0-9][0-9]")
set(ENV{PATH} "${dir}/bin:${realpath}")

set(ENV{PATH} "/usr/bin:/bin")
file(WRITE "${dir}/m.sel" "SOURCE_SEARCH youtube chip\n@search_wait\n")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("missing yt-dlp" "${o}${e}" "search_failed")
need("missing state" "${o}${e}" "yt-dlp not found")

# I285c: a Finder-launched app has PATH=/usr/bin:/bin; yt-dlp is found through the appended Homebrew dirs (here the fake dir).
set(ENV{SELECTA_YTDLP_DIRS} "${dir}/bin")
execute_process(COMMAND "${CLI}" script "${dir}/m.sel" --db "${db}"
  OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
need("found through the extra dirs" "${o}${e}" "youtube:aaaaaaaaaaa")
file(REMOVE_RECURSE "${dir}")
message(STATUS "youtube_search_ok")
