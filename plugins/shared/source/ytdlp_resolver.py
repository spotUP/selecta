# Persistent yt-dlp resolver (row YOUTUBE SLOW START, design 2026-11-23-i285g-youtube-video.md section 11 and
# 2026-11-24-i285p-ytdlp-sites.md section 5). Started by plugins/shared/source/ytdlp.c with yt-dlp's own interpreter:
# `<python> -c <this file> <socket> <owner pid> <yt-dlp path>`. One per app process serves every yt-dlp site.
# It imports yt_dlp once and then, per connection on the Unix socket, forks a child that runs yt_dlp.main() with the
# play pipe's arguments and stdout on the socket: each play skips the 5-12 s Python start-up and module import.
# Request: one JSON line, one of (row I285p-P6, sites design section 5)
#   {"op":"play","source":"<site id>","url":"<https URL>" | "id":"<YouTube id>","login":"none|safari|chrome|firefox","start":<s>,
#    "info":"<spool name for --write-info-json, first play only, or empty>"}
#   {"op":"json","source":"<site id>","url":"<https URL | the site's search prefix + query>","login":...} (--dump-single-json)
#   {"op":"ping"}
# The url is checked against the site's row of SITES (a copy of the C path_ok rules, tests/net/ytdlp_resolver.cmake), then argv is
# built here: nothing reaches a shell. Reply: play/json = yt-dlp's stdout, then close (no bytes = failure); ping = {"ok":true}.
# Exits when the owner pid is gone, after IDLE_S without a request, or on SIGTERM; removes its socket.
import json, os, re, select, signal, socket, sys

IDLE_S = 1200
sock_path, owner, ytdlp = sys.argv[1], int(sys.argv[2]), sys.argv[3]
sys.path[:0] = [ytdlp, os.path.dirname(ytdlp)]  # a zipapp yt-dlp imports from itself; a test fake from its dir
import yt_dlp  # noqa: E402  the point of this process
try:
    import yt_dlp.extractor.youtube  # noqa: F401  the extractor every request uses
except Exception:
    pass

LOGIN = ("safari", "chrome", "firefox")


ARG_ID = re.compile(r"[A-Za-z0-9_-]{11}")  # a YouTube id
_SEG = r"(?!\.+(?:/|$))[A-Za-z0-9._~-]+"  # ytdlp_site.inc path_ok: a segment, never "." or ".."
# Per site: (page URL rule, yt-dlp search prefix or None). Mirrors the C rules: ytdlp_site.inc path_ok (soundcloud, vimeo),
# bandcamp.c shape_ok, mixcloud.c mx_path_ok / mx_pl_ok + mx_play_arg, youtube.c pl_ok + playlist_url.
SITES = {
    "youtube": (re.compile(r"https://www\.youtube\.com/playlist\?list=[A-Za-z0-9_-]{2,48}"), "ytsearch25:"),
    "soundcloud": (re.compile(r"https://soundcloud\.com/" + _SEG + "(?:/" + _SEG + "){0,2}"), "scsearch25:"),
    "vimeo": (re.compile(r"https://vimeo\.com/" + _SEG + "(?:/" + _SEG + "){0,2}"), None),
    "bandcamp": (re.compile(r"https://[a-z0-9-]{1,80}\.bandcamp\.com/(?:track|album)/[a-z0-9_-]{1,80}"), None),
    "mixcloud": (re.compile(r"https://www\.mixcloud\.com/[A-Za-z0-9_-]{1,80}/(?:playlists/)?[A-Za-z0-9_-]{1,80}/"), None),
}
URL_MAX = 220  # SITE_MAX_PATH 200 + scheme


def site_url_ok(source, url, search):
    row = SITES.get(source) if isinstance(source, str) else None
    if row is None or not isinstance(url, str) or len(url) > URL_MAX + 400:
        return False
    if search and row[1] and url.startswith(row[1]):  # a search term: free text after the prefix, but no control bytes
        q = url[len(row[1]):]
        return 0 < len(q) <= 400 and not any(ord(c) < 32 or ord(c) == 127 for c in q)
    return len(url) <= URL_MAX and row[0].fullmatch(url) is not None


def login_args(r):
    login = r.get("login", "none")
    return ["--cookies-from-browser", login] if login in LOGIN else []


def play_argv(r):
    start, info = r.get("start", 0), r.get("info", "")
    if "url" in r:
        arg = r["url"]
        if not site_url_ok(r.get("source"), arg, False):
            return None
    else:  # the YouTube form: a bare id
        arg = r.get("id", "")
        if r.get("source", "youtube") != "youtube" or not isinstance(arg, str) or not ARG_ID.fullmatch(arg):
            return None
    if not isinstance(start, int) or not 0 <= start <= 86400 or not isinstance(info, str):
        return None
    if info and (start != 0 or not info.startswith("/")):  # the info JSON goes with a first play only, into the spool
        return None
    a = ["--no-warnings", "--socket-timeout", "15"] + login_args(r)
    a += ["-f", "bestaudio[ext=webm]/bestaudio", "--no-playlist"]
    if start > 0:
        a += ["--download-sections", "*%d-" % start]
    if info:
        a += ["--write-info-json", "-o", "infojson:" + info]
    return a + ["-o", "-", arg]


def json_argv(r):
    """The search / playlist dump of ytdlp_open_json: same arguments as its one-shot command."""
    url = r.get("url")
    if not site_url_ok(r.get("source"), url, True):
        return None
    return ["--no-warnings", "--socket-timeout", "15"] + login_args(r) + ["--dump-single-json", "--flat-playlist", url]


def serve_one(conn):
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)  # the play pipe was killed: die with it
    conn.settimeout(5)
    line = b""
    while not line.endswith(b"\n") and len(line) < 2048:
        b = conn.recv(2048)
        if not b:
            break
        line += b
    conn.settimeout(None)
    r = json.loads(line or b"{}")
    if r.get("op") == "ping":
        conn.sendall(b'{"ok":true}\n')
        return
    argv = {"play": play_argv, "json": json_argv}.get(r.get("op"), lambda _: None)(r)
    if argv is None:
        return
    null = os.open(os.devnull, os.O_WRONLY)
    os.dup2(null, 2)
    os.dup2(conn.fileno(), 1)
    try:
        yt_dlp.main(argv)
    except SystemExit:
        pass
    sys.stdout.flush()


def alive(pid):
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True


def main():
    probe = socket.socket(socket.AF_UNIX)
    try:
        probe.connect(sock_path)
        return  # another resolver already serves this socket
    except OSError:
        pass
    finally:
        probe.close()
    try:
        os.unlink(sock_path)
    except FileNotFoundError:
        pass
    os.umask(0o077)
    srv = socket.socket(socket.AF_UNIX)
    srv.bind(sock_path)
    srv.listen(8)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    idle = 0
    try:
        while alive(owner) and idle < IDLE_S:
            while True:  # reap finished children
                try:
                    if os.waitpid(-1, os.WNOHANG)[0] == 0:
                        break
                except ChildProcessError:
                    break
            if not select.select([srv], [], [], 5)[0]:
                idle += 5
                continue
            idle = 0
            conn, _ = srv.accept()
            if os.fork() == 0:
                code = 0
                try:
                    srv.close()
                    serve_one(conn)
                except Exception:
                    code = 1
                os._exit(code)
            conn.close()
    finally:
        try:
            os.unlink(sock_path)
        except OSError:
            pass


main()
