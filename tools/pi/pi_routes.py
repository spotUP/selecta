"""selecta-pi feature routes (plan 2026-11-25-pi-offload sections 2-5, rows I1530d-g, I1522e).

register(cfg) adds the routes of the features named in cfg["features"] to selecta_pi.ROUTES. A feature that is
off has no route (404), so Selecta falls back to its own no-Pi path. Handlers return (status, ctype, body) where
body is bytes or an iterator of byte chunks (streamed, no Content-Length). External tools (selecta-cli, ffmpeg,
atvremote) and the network are reached through the module functions run/popen/urlopen so the tests can stub them.

Routes (all need the shared key except /tv/, which the Apple TV fetches itself; LAN only):
  POST /pcm?name=&rate=&ch=&start=&subsong=  decode (A3): body = song file, answer = raw s16 big-endian PCM
  GET  /fetch?url=                           tls (B-T4): the Pi does the https request, answers the body as is
  GET|POST /cover?url=&w=&h=&colors=         covers (C3): scaled + dithered GIF (colors 0 = JPEG, RTG)
  GET  /search?q=&page=&n=                   catalogue (C2): TSV source, path, title, author from SQLite FTS5
  GET  /parse?url=&items=&fields=            parse (C4): JSON fetched + flattened on the Pi to TSV lines
  GET  /record/start?artist=&title=, /record/stop   record (D1): ALSA input to FLAC
  GET  /scrobble?artist=&title=&album=&duration=&ts=&now=   scrobble (D2): Last.fm + ListenBrainz
  GET  /tv/<file>                            tv (I1522e): the HLS the grabber pipeline writes (amiga_tv.py)
"""
import array
import hashlib
import json
import os
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request
import wave

run = subprocess.run
popen = subprocess.Popen
urlopen = urllib.request.urlopen

PCM_RATES = (11025, 22050, 44100, 48000)
UA = "selecta-pi"


def _q(q, name, default=""):
    return (q.get(name) or [default])[0]


def _int(q, name, default, lo, hi):
    try:
        v = int(_q(q, name, str(default)))
    except ValueError:
        return default
    return min(max(v, lo), hi)


def _err(status, text):
    return status, "text/plain", (text + "\n").encode()


def _body(req):
    n = int(req.headers.get("Content-Length") or 0)
    return req.rfile.read(n) if n > 0 else b""


def _http_url(url):
    return urllib.parse.urlsplit(url).scheme in ("http", "https")


# ---- A3 decode -------------------------------------------------------------------------------------------------

def wav_to_s16be(wav_path, channels):
    """Raw s16 big-endian PCM of a 16-bit wav, folded to mono when channels is 1 (Paula/AHI take it with no swap)."""
    with wave.open(wav_path, "rb") as w:
        if w.getsampwidth() != 2:
            raise ValueError("render wrote %d-byte samples" % w.getsampwidth())
        src_ch = w.getnchannels()
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder == "little":
        a.byteswap()  # wav is little-endian; swap to big-endian here so the 68k never does
    if channels == 1 and src_ch == 2:
        b = array.array("h", a.tobytes())
        if sys.byteorder == "little":
            b.byteswap()  # back to native for the arithmetic
        m = array.array("h", ((b[i] + b[i + 1]) >> 1 for i in range(0, len(b) - 1, 2)))
        if sys.byteorder == "little":
            m.byteswap()
        return m.tobytes()
    return a.tobytes()


def make_pcm(cfg):
    cli = cfg.get("selecta_cli", "/usr/local/bin/selecta-cli")

    def pcm(req, q):
        song = _body(req)
        if not song:
            return _err(400, "POST the song file as the body")
        name = os.path.basename(_q(q, "name", "song.mod")) or "song.mod"  # the extension picks the player
        rate = _int(q, "rate", 44100, 8000, 48000)
        rate = min(PCM_RATES, key=lambda r: abs(r - rate))
        ch = _int(q, "ch", 2, 1, 2)
        start = _int(q, "start", 0, 0, 24 * 3600)
        d = tempfile.mkdtemp(prefix="selecta-pi-")
        try:
            src, out = os.path.join(d, name), os.path.join(d, "o.wav")
            with open(src, "wb") as f:
                f.write(song)
            # shortcut: renders the whole song before the first byte (a few seconds on a Pi 4); stream from
            # selecta-cli stdout once render can write raw PCM to "-".
            args = [cli, "render", src, "--output", out, "--rate", str(rate),
                    "--seconds", str(_int(q, "seconds", 1200, 1, 7200))]
            if start:
                args += ["--seek-ms", str(start * 1000)]
            if _q(q, "subsong"):
                args += ["--subsong", str(_int(q, "subsong", 0, 0, 255))]
            r = run(args, capture_output=True, timeout=600)
            if r.returncode != 0 or not os.path.exists(out):
                return _err(415, "render failed rc %d" % r.returncode)
            return 200, "audio/L16;rate=%d;channels=%d" % (rate, ch), wav_to_s16be(out, ch)
        finally:
            shutil.rmtree(d, ignore_errors=True)

    return pcm


# ---- B-T4 https through the Pi ---------------------------------------------------------------------------------

def fetch(req, q):
    url = _q(q, "url")
    if not _http_url(url):
        return _err(400, "url must be http or https")
    hdr = {"User-Agent": req.headers.get("User-Agent") or UA}
    if req.headers.get("Range"):
        hdr["Range"] = req.headers["Range"]
    try:
        with urlopen(urllib.request.Request(url, headers=hdr), timeout=30) as r:
            return r.status, r.headers.get("Content-Type", "application/octet-stream"), r.read()
    except urllib.error.HTTPError as e:
        return e.code, "text/plain", e.read()
    except (OSError, ValueError) as e:
        return _err(502, "fetch failed: %s" % e)


# ---- C3 covers -------------------------------------------------------------------------------------------------

def cover_args(w, h, colors):
    """ffmpeg filter for a cover scaled into w x h; colors 2..256 = dithered GIF palette, 0 = JPEG (RTG true colour)."""
    scale = "scale=%d:%d:force_original_aspect_ratio=decrease" % (w, h)
    if colors == 0:
        return ["-vf", scale, "-f", "image2", "-c:v", "mjpeg", "-q:v", "4"], "image/jpeg"
    vf = "%s,split[a][b];[a]palettegen=max_colors=%d:stats_mode=single[p];[b][p]paletteuse=dither=bayer" % (scale, colors)
    return ["-filter_complex", vf, "-f", "gif"], "image/gif"


def cover(req, q):
    w, h = _int(q, "w", 128, 16, 1024), _int(q, "h", 128, 16, 1024)
    colors = _int(q, "colors", 256, 0, 256)
    if 0 < colors < 2:
        colors = 2
    img = _body(req)
    if not img:
        st, _, img = fetch(req, q)
        if st != 200:
            return _err(502, "cover fetch failed %d" % st)
    extra, ctype = cover_args(w, h, colors)
    r = run(["ffmpeg", "-v", "error", "-i", "pipe:0", *extra, "-frames:v", "1", "pipe:1"], input=img,
            capture_output=True, timeout=60)
    if r.returncode != 0 or not r.stdout:
        return _err(415, "cover convert failed")
    return 200, ctype, r.stdout


# ---- C2 catalogue ----------------------------------------------------------------------------------------------

def build_catalogue(db_path, tsv_lines):
    """(Re)builds the FTS5 index from 'source<TAB>path<TAB>title<TAB>author' lines; returns the row count."""
    con = sqlite3.connect(db_path)
    con.execute("DROP TABLE IF EXISTS cat")
    con.execute("CREATE VIRTUAL TABLE cat USING fts5(source UNINDEXED, path, title, author)")
    n = 0
    for line in tsv_lines:
        p = line.rstrip("\n").split("\t")
        if len(p) >= 2:
            con.execute("INSERT INTO cat VALUES (?,?,?,?)", (p + ["", ""])[:4])
            n += 1
    con.commit()
    con.close()
    return n


def _tsv_text(b):
    # Latin-1 fallback per bad line: 'replace' turns 0xfc into U+FFFD (path and search word lost) and SQLite rejects
    # surrogateescape's lone surrogates, so a legacy 8-bit name (Modland 'M\xfcller') stays readable and searchable.
    try:
        return b.decode("utf-8")
    except UnicodeDecodeError:
        return b.decode("latin-1")


def build_catalogue_file(tsv_path, db_path):
    """Builds db_path from a `selecta-cli library export-catalogue` TSV; a running /search keeps the old db until
    the new one is complete (atomic rename)."""
    tmp = db_path + ".new"
    if os.path.exists(tmp):
        os.remove(tmp)
    with open(tsv_path, "rb") as f:
        n = build_catalogue(tmp, (_tsv_text(b) for b in f))
    os.replace(tmp, db_path)
    return n


def fts_query(text):
    """Every word as a quoted prefix term, so user text never reaches FTS5 syntax."""
    words = [w.replace('"', "") for w in text.split()]
    return " ".join('"%s"*' % w for w in words if w)


def make_search(cfg):
    db = cfg.get("catalogue_db", "/var/lib/selecta-pi/catalogue.db")

    def search(req, q):
        match = fts_query(_q(q, "q"))
        if not match:
            return _err(400, "q is empty")
        n = _int(q, "n", 50, 1, 200)
        page = _int(q, "page", 0, 0, 10000)
        try:
            con = sqlite3.connect("file:%s?mode=ro" % db, uri=True)
            rows = con.execute("SELECT source, path, title, author FROM cat WHERE cat MATCH ? ORDER BY rank "
                               "LIMIT ? OFFSET ?", (match, n, page * n)).fetchall()
            con.close()
        except sqlite3.Error as e:
            return _err(503, "catalogue: %s" % e)
        return 200, "text/tab-separated-values", "".join("\t".join(r) + "\n" for r in rows).encode()

    return search


# ---- C4 heavy parses -------------------------------------------------------------------------------------------

_pace_lock = threading.Lock()
_pace_last = [0.0]


def _pace(seconds):
    with _pace_lock:
        wait = _pace_last[0] + seconds - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        _pace_last[0] = time.monotonic()


def flatten(doc, items, fields):
    """TSV lines: one per element of the list at dotted path `items`, columns = dotted `fields` (tabs/newlines blanked)."""
    def get(o, path):
        for k in [p for p in path.split(".") if p]:
            if isinstance(o, dict):
                o = o.get(k)
            elif isinstance(o, list) and k.isdigit() and int(k) < len(o):
                o = o[int(k)]
            else:
                return ""
        return "" if o is None or isinstance(o, (dict, list)) else str(o)

    lst = doc
    for k in [p for p in items.split(".") if p]:
        lst = lst.get(k) if isinstance(lst, dict) else None
    if not isinstance(lst, list):
        lst = []
    clean = lambda s: s.replace("\t", " ").replace("\n", " ")
    return "".join("\t".join(clean(get(e, f)) for f in fields) + "\n" for e in lst)


def make_parse(cfg):
    def parse(req, q):
        url = _q(q, "url")
        if not _http_url(url):
            return _err(400, "url must be http or https")
        fields = [f for f in _q(q, "fields").split(",") if f]
        if not fields:
            return _err(400, "fields is empty")
        hdr = {"User-Agent": UA}
        if urllib.parse.urlsplit(url).hostname in ("demozoo.org", "www.demozoo.org"):
            _pace(1.0)  # Demozoo asks for 1 request per second; the key stays on the Pi
            if cfg.get("demozoo_key"):
                hdr["Authorization"] = "Token " + cfg["demozoo_key"]
        try:
            with urlopen(urllib.request.Request(url, headers=hdr), timeout=60) as r:
                doc = json.loads(r.read())
        except (OSError, ValueError) as e:
            return _err(502, "parse fetch failed: %s" % e)
        return 200, "text/tab-separated-values", flatten(doc, _q(q, "items"), fields).encode()

    return parse


# ---- D1 record -------------------------------------------------------------------------------------------------

def safe_name(s):
    keep = "".join(c if c.isalnum() or c in " -_.,()&'" else "_" for c in s).strip(" .")
    return keep[:80] or "Unknown"


def make_record(cfg):
    state = {"proc": None, "path": ""}
    lock = threading.Lock()
    out_dir = cfg.get("record_dir", "/var/lib/selecta-pi/recordings")
    device = cfg.get("record_device", "hw:CARD=STK1160,DEV=0")  # by card name: the index moves; set "stk" (dsnoop) to share with camserver

    def stop_locked():
        p = state["proc"]
        state["proc"] = None
        if p is not None and p.poll() is None:
            p.terminate()  # ffmpeg finishes the FLAC on SIGTERM
            try:
                p.wait(timeout=10)
            except subprocess.TimeoutExpired:
                p.kill()

    def start(req, q):
        name = "%s - %s.flac" % (safe_name(_q(q, "artist", "Unknown")), safe_name(_q(q, "title", "Unknown")))
        with lock:
            stop_locked()  # a new track ends the last file
            os.makedirs(out_dir, exist_ok=True)
            state["path"] = os.path.join(out_dir, name)
            state["proc"] = popen(["ffmpeg", "-v", "error", "-y", "-f", "alsa", "-ac", "2", "-ar", "48000",
                                   "-i", device, "-c:a", "flac", state["path"]],
                                  stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return 200, "text/plain", ("recording %s\n" % name).encode()

    def stop(req, q):
        with lock:
            was = state["proc"] is not None
            stop_locked()
        return 200, "text/plain", (("saved %s\n" % os.path.basename(state["path"])) if was else "idle\n").encode()

    return start, stop


# ---- D2 scrobble -----------------------------------------------------------------------------------------------

def lastfm_sig(params, secret):
    return hashlib.md5(("".join(k + params[k] for k in sorted(params)) + secret).encode()).hexdigest()


def make_scrobble(cfg):
    def post(url, data, headers):
        req = urllib.request.Request(url, data=data, headers=dict(headers, **{"User-Agent": UA}), method="POST")
        with urlopen(req, timeout=20) as r:
            return r.status

    def scrobble(req, q):
        artist, title = _q(q, "artist"), _q(q, "title")
        if not artist or not title:
            return _err(400, "artist and title are needed")
        now = _q(q, "now") == "1"
        ts = str(_int(q, "ts", int(time.time()), 0, 2 ** 31 - 1))
        done = []
        if cfg.get("lastfm_api_key") and cfg.get("lastfm_secret") and cfg.get("lastfm_session"):
            p = {"method": "track.updateNowPlaying" if now else "track.scrobble", "artist": artist, "track": title,
                 "api_key": cfg["lastfm_api_key"], "sk": cfg["lastfm_session"]}
            if _q(q, "album"):
                p["album"] = _q(q, "album")
            if not now:
                p["timestamp"] = ts
            p["api_sig"] = lastfm_sig(p, cfg["lastfm_secret"])
            p["format"] = "json"
            try:
                done.append("lastfm %d" % post("https://ws.audioscrobbler.com/2.0/",
                                               urllib.parse.urlencode(p).encode(),
                                               {"Content-Type": "application/x-www-form-urlencoded"}))
            except OSError as e:
                done.append("lastfm failed %s" % e)
        if cfg.get("listenbrainz_token"):
            meta = {"artist_name": artist, "track_name": title}
            if _q(q, "album"):
                meta["release_name"] = _q(q, "album")
            listen = {"track_metadata": meta}
            if not now:
                listen["listened_at"] = int(ts)
            body = json.dumps({"listen_type": "playing_now" if now else "single", "payload": [listen]}).encode()
            try:
                done.append("listenbrainz %d" % post("https://api.listenbrainz.org/1/submit-listens", body,
                                                     {"Content-Type": "application/json",
                                                      "Authorization": "Token " + cfg["listenbrainz_token"]}))
            except OSError as e:
                done.append("listenbrainz failed %s" % e)
        if not done:
            return _err(503, "no scrobble account set in selecta-pi.conf")
        return 200, "text/plain", ("\n".join(done) + "\n").encode()

    return scrobble


# ---- I1522e TV -------------------------------------------------------------------------------------------------

TV_TYPES = {".m3u8": "application/vnd.apple.mpegurl", ".m4s": "video/iso.segment", ".mp4": "video/mp4"}


def make_tv(cfg):
    root = cfg.get("tv_dir", "/run/selecta-pi/tv")

    def tv(req, path):
        name = os.path.basename(path)  # no subdirectories, no ..
        ext = os.path.splitext(name)[1]
        if ext not in TV_TYPES:
            return _err(404, "not found")
        try:
            with open(os.path.join(root, name), "rb") as f:
                return 200, TV_TYPES[ext], f.read()
        except OSError:
            return _err(404, "not found")

    return tv


def guarded(path, handler):
    """A missing helper binary (selecta-cli, ffmpeg, atvremote: FileNotFoundError from run/popen) answers a clear
    HTTP error instead of killing the request with an empty reply: 415 for /pcm (no decoder on this Pi), else 503;
    a helper that overruns its timeout answers 504."""
    def wrapped(*a):
        try:
            return handler(*a)
        except FileNotFoundError as e:
            tool = os.path.basename(str(e.filename or "helper"))
            if path == "/pcm":
                return _err(415, "no decoder on this Pi (%s missing)" % tool)
            return _err(503, "helper %s missing on this Pi" % tool)
        except subprocess.TimeoutExpired as e:
            return _err(504, "helper %s timed out" % os.path.basename(str(e.cmd[0] if e.cmd else "helper")))
    return wrapped


def register(cfg, routes, open_prefixes):
    feats = set(f for f in cfg.get("features", "").split(",") if f)
    if "decode" in feats:
        routes["/pcm"] = guarded("/pcm", make_pcm(cfg))
    if "tls" in feats:
        routes["/fetch"] = guarded("/fetch", fetch)
    if "covers" in feats:
        routes["/cover"] = guarded("/cover", cover)
    if "catalogue" in feats:
        routes["/search"] = guarded("/search", make_search(cfg))
        routes["/parse"] = guarded("/parse", make_parse(cfg))
    if "record" in feats:
        start, stop = make_record(cfg)
        routes["/record/start"] = guarded("/record/start", start)
        routes["/record/stop"] = guarded("/record/stop", stop)
    if "scrobble" in feats:
        routes["/scrobble"] = guarded("/scrobble", make_scrobble(cfg))
    if "tv" in feats:
        open_prefixes["/tv/"] = guarded("/tv/", make_tv(cfg))


if __name__ == "__main__":
    # install.sh step: python3 pi_routes.py build-catalogue <tsv> <db>
    if len(sys.argv) != 4 or sys.argv[1] != "build-catalogue":
        sys.exit("usage: pi_routes.py build-catalogue <catalogue.tsv> <catalogue.db>")
    print("catalogue_rows=%d" % build_catalogue_file(sys.argv[2], sys.argv[3]))
