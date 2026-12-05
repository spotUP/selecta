# Row I285p-P6 (design 2026-11-24-i285p-ytdlp-sites section 5): the persistent resolver's "url" and "json" ops. The resolver runs
# for real with python3 and a fake yt_dlp module (no network, no Selecta binary); a client sends one JSON line per connection:
#  1. play by url and json (page URL or the site's search term) are served for every site row; the argv yt-dlp gets is the one-shot's;
#  2. the YouTube "id" form keeps working;
#  3. a URL outside its site's rule (other host, "..", a quote or ';', wrong charset, a search on a site without one, an unknown
#     source, an id sent as another source, a control byte in a query) gets no bytes and never reaches yt-dlp.
# This is the check that the .py table mirrors the C path_ok rules (ytdlp_site.inc, bandcamp.c, mixcloud.c, youtube.c).
# -DWORK=<scratch dir> -DRESOLVER=<plugins/shared/source/ytdlp_resolver.py>
find_program(PY python3)
if(NOT PY)
  message("ytdlp_resolver_ok (skipped: no python3)")
  return()
endif()
set(dir "${WORK}/ytdlp-resolver")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}/bin/yt_dlp")
file(WRITE "${dir}/bin/yt_dlp/__init__.py" "import sys
def main(argv):
    with open('${dir}/argv.log', 'a') as f:
        f.write(' '.join(argv) + '\\n')
    sys.stdout.write('OK\\n')
    sys.stdout.flush()
")
file(WRITE "${dir}/drive.py" [=[
import json, os, socket, subprocess, sys, time
res, d = sys.argv[1], sys.argv[2]
sock = os.path.join(d, "r.sock")
p = subprocess.Popen([sys.executable, res, sock, str(os.getpid()), os.path.join(d, "bin", "yt-dlp")])
for _ in range(100):
    if os.path.exists(sock):
        break
    time.sleep(0.1)

def ask(r):
    s = socket.socket(socket.AF_UNIX)
    s.connect(sock)
    s.sendall((r if isinstance(r, str) else json.dumps(r)).encode() + b"\n")
    out = b""
    while True:
        b = s.recv(4096)
        if not b:
            return out
        out += b

good = [
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/some-user/tune-one", "start": 0},
    {"op": "play", "source": "vimeo", "url": "https://vimeo.com/111/abc123", "start": 30},
    {"op": "play", "source": "bandcamp", "url": "https://artist-1.bandcamp.com/track/a_song"},
    {"op": "play", "source": "mixcloud", "url": "https://www.mixcloud.com/User_1/show-2/", "login": "safari"},
    {"op": "play", "source": "youtube", "id": "jNQXAC9IVRw"},
    {"op": "play", "id": "jNQXAC9IVRw"},
    {"op": "json", "source": "soundcloud", "url": "scsearch25:it's a \"q\"; $(x)"},
    {"op": "json", "source": "youtube", "url": "ytsearch25:hello"},
    {"op": "json", "source": "youtube", "url": "https://www.youtube.com/playlist?list=PLabc_-1"},
    {"op": "json", "source": "soundcloud", "url": "https://soundcloud.com/u/sets/x"},
    {"op": "json", "source": "vimeo", "url": "https://vimeo.com/showcase/123"},
    {"op": "json", "source": "bandcamp", "url": "https://artist.bandcamp.com/album/al-1"},
    {"op": "json", "source": "mixcloud", "url": "https://www.mixcloud.com/u/playlists/p1/"},
]
bad = [
    {"op": "play", "source": "soundcloud", "url": "https://evil.example/u/t"},
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/../x"},
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/u/a'b"},
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/u/a;b"},
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/a/b/c/d"},
    {"op": "play", "source": "vimeo", "url": "https://soundcloud.com/u/t"},
    {"op": "play", "source": "bandcamp", "url": "https://Artist.bandcamp.com/track/x"},
    {"op": "play", "source": "bandcamp", "url": "https://a.bandcamp.com/merch/x"},
    {"op": "play", "source": "mixcloud", "url": "https://www.mixcloud.com/u/show"},
    {"op": "play", "source": "web", "url": "https://example.com/x"},
    {"op": "play", "source": "vimeo", "id": "jNQXAC9IVRw"},
    {"op": "play", "source": "soundcloud", "url": "https://soundcloud.com/u/t", "start": -1},
    {"op": "json", "source": "vimeo", "url": "scsearch25:x"},
    {"op": "json", "source": "soundcloud", "url": "ytsearch25:x"},
    {"op": "json", "source": "soundcloud", "url": "scsearch25:a\u0001b"},
    {"op": "json", "source": "soundcloud", "url": "scsearch25:"},
    {"op": "json", "id": "jNQXAC9IVRw"},
    {"op": "shell", "source": "soundcloud", "url": "https://soundcloud.com/u/t"},
    "not json",
]
fail = []
for r in good:
    if ask(r) != b"OK\n":
        fail.append("refused: %r" % (r,))
for r in bad:
    if ask(r) != b"":
        fail.append("served: %r" % (r,))
time.sleep(0.5)
log = open(os.path.join(d, "argv.log")).read().splitlines() if os.path.exists(os.path.join(d, "argv.log")) else []
want = {
    "--no-warnings --socket-timeout 15 -f bestaudio[ext=webm]/bestaudio --no-playlist -o - https://soundcloud.com/some-user/tune-one",
    "--no-warnings --socket-timeout 15 -f bestaudio[ext=webm]/bestaudio --no-playlist --download-sections *30- -o - https://vimeo.com/111/abc123",
    "--no-warnings --socket-timeout 15 --cookies-from-browser safari -f bestaudio[ext=webm]/bestaudio --no-playlist -o - https://www.mixcloud.com/User_1/show-2/",
    "--no-warnings --socket-timeout 15 -f bestaudio[ext=webm]/bestaudio --no-playlist -o - jNQXAC9IVRw",
    "--no-warnings --socket-timeout 15 --dump-single-json --flat-playlist scsearch25:it's a \"q\"; $(x)",
    "--no-warnings --socket-timeout 15 --dump-single-json --flat-playlist https://www.mixcloud.com/u/playlists/p1/",
}
for w in want:
    if w not in log:
        fail.append("argv missing: " + w)
if len(log) != len(good):
    fail.append("yt-dlp ran %d times, want %d:\n%s" % (len(log), len(good), "\n".join(log)))
p.terminate()
p.wait(10)
if os.path.exists(sock):
    fail.append("socket left after SIGTERM")
print("\n".join(fail) if fail else "ytdlp_resolver_ok")
]=])
execute_process(COMMAND "${PY}" "${dir}/drive.py" "${RESOLVER}" "${dir}" OUTPUT_VARIABLE o ERROR_VARIABLE e RESULT_VARIABLE rc TIMEOUT 60)
if(NOT rc EQUAL 0 OR NOT o MATCHES "^ytdlp_resolver_ok")
  message(FATAL_ERROR "I285p-P6 resolver: rc=${rc}\n${o}${e}")
endif()
message("ytdlp_resolver_ok")
