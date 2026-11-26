# Persistent yt-dlp resolver (row YOUTUBE SLOW START, design 2026-11-23-i285g-youtube-video.md section 11 and
# 2026-11-24-i285p-ytdlp-sites.md section 5). Started by plugins/shared/source/ytdlp.c with yt-dlp's own interpreter:
# `<python> -c <this file> <socket> <owner pid> <yt-dlp path>`. One per app process serves every yt-dlp site.
# It imports yt_dlp once and then, per connection on the Unix socket, forks a child that runs yt_dlp.main() with the
# play pipe's arguments and stdout on the socket: each play skips the 5-12 s Python start-up and module import.
# Request: one JSON line {"op":"play","arg":"<YouTube id | https URL>","login":"none|safari|chrome|firefox","start":<s>,
# "info":"<spool name for --write-info-json, first play only, or empty>"} ("id" is read when "arg" is absent) or {"op":"ping"}.
# Reply: play = the raw media bytes, then close (no bytes = failure); ping = {"ok":true}.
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
# shortcut: one https URL charset for every site, not the per-site host table of ytdlp-sites design section 5; the C side already
# checked the path with the site's path_ok and the socket is owner-only. Add the table when a request can come from elsewhere.
ARG_URL = re.compile(r"https://[A-Za-z0-9.-]+(/[A-Za-z0-9._~:/?#@!$&()*+,;=%-]*)?")


def play_argv(r):
    arg, start, login, info = r.get("arg", r.get("id", "")), r.get("start", 0), r.get("login", "none"), r.get("info", "")
    if not isinstance(arg, str) or not (ARG_ID.fullmatch(arg) or ARG_URL.fullmatch(arg)):
        return None
    if not isinstance(start, int) or not 0 <= start <= 86400 or not isinstance(info, str):
        return None
    if info and (start != 0 or not info.startswith("/")):  # the info JSON goes with a first play only, into the spool
        return None
    a = ["--no-warnings", "--socket-timeout", "15"]
    if login in LOGIN:
        a += ["--cookies-from-browser", login]
    a += ["-f", "bestaudio[ext=webm]/bestaudio", "--no-playlist"]
    if start > 0:
        a += ["--download-sections", "*%d-" % start]
    if info:
        a += ["--write-info-json", "-o", "infojson:" + info]
    return a + ["-o", "-", arg]


def serve_one(conn):
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)  # the play pipe was killed: die with it
    conn.settimeout(5)
    line = b""
    while not line.endswith(b"\n") and len(line) < 512:
        b = conn.recv(512)
        if not b:
            break
        line += b
    conn.settimeout(None)
    r = json.loads(line or b"{}")
    if r.get("op") == "ping":
        conn.sendall(b'{"ok":true}\n')
        return
    argv = play_argv(r) if r.get("op") == "play" else None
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
