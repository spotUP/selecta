import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import array
import hashlib
import io
import json
import subprocess
import tempfile
import unittest
import wave

import pi_routes as pr


class Req:
    def __init__(self, body=b"", headers=None):
        self.headers = dict(headers or {})
        if body:
            self.headers["Content-Length"] = str(len(body))
        self.rfile = io.BytesIO(body)


class Resp(io.BytesIO):
    def __init__(self, data, status=200, ctype="application/json"):
        super().__init__(data)
        self.status = status
        self.headers = {"Content-Type": ctype}


def q(**kw):
    return {k: [str(v)] for k, v in kw.items()}


class Done:
    def __init__(self, rc=0, stdout=b""):
        self.returncode, self.stdout = rc, stdout


class RoutesTest(unittest.TestCase):
    def setUp(self):
        self.saved = (pr.run, pr.popen, pr.urlopen)
        self.d = tempfile.mkdtemp()

    def tearDown(self):
        pr.run, pr.popen, pr.urlopen = self.saved

    def write_wav(self, path, frames, ch):
        with wave.open(path, "wb") as w:
            w.setnchannels(ch)
            w.setsampwidth(2)
            w.setframerate(44100)
            w.writeframes(array.array("h", frames).tobytes() if sys.byteorder == "little" else b"")

    def test_wav_to_s16be_stereo_and_mono(self):
        p = os.path.join(self.d, "a.wav")
        self.write_wav(p, [1, 3, -4, -2], 2)
        self.assertEqual(pr.wav_to_s16be(p, 2), b"\x00\x01\x00\x03\xff\xfc\xff\xfe")
        self.assertEqual(pr.wav_to_s16be(p, 1), b"\x00\x02\xff\xfd")

    def test_pcm_renders_and_answers_big_endian(self):
        seen = {}

        def fake_run(args, **kw):
            seen["args"] = args
            self.write_wav(args[args.index("--output") + 1], [256, 512], 2)
            return Done()

        pr.run = fake_run
        st, ctype, body = pr.make_pcm({})(Req(b"MOD"), q(name="x/../tune.ahx", rate=22000, ch=2, start=5))
        self.assertEqual((st, body), (200, b"\x01\x00\x02\x00"))
        self.assertIn("rate=22050", ctype)
        self.assertTrue(seen["args"][2].endswith("/tune.ahx"))
        self.assertIn("--seek-ms", seen["args"])
        self.assertEqual(pr.make_pcm({})(Req(), q())[0], 400)
        pr.run = lambda a, **k: Done(rc=3)
        self.assertEqual(pr.make_pcm({})(Req(b"x"), q())[0], 415)

    def test_fetch_passes_range_and_rejects_other_schemes(self):
        got = {}

        def fake_open(req, timeout):
            got["range"] = req.headers.get("Range")
            return Resp(b"body", 206, "text/html")

        pr.urlopen = fake_open
        self.assertEqual(pr.fetch(Req(headers={"Range": "bytes=0-9"}), q(url="https://a.b/c")), (206, "text/html", b"body"))
        self.assertEqual(got["range"], "bytes=0-9")
        self.assertEqual(pr.fetch(Req(), q(url="file:///etc/passwd"))[0], 400)

    def test_cover_args(self):
        args, ctype = pr.cover_args(64, 48, 32)
        self.assertEqual(ctype, "image/gif")
        self.assertIn("max_colors=32", args[1])
        self.assertEqual(pr.cover_args(64, 48, 0)[1], "image/jpeg")
        pr.run = lambda a, **k: Done(stdout=b"GIF89a")
        self.assertEqual(pr.cover(Req(b"jpegbytes"), q(w=64, colors=1)), (200, "image/gif", b"GIF89a"))

    def test_catalogue_build_and_search(self):
        db = os.path.join(self.d, "c.db")
        n = pr.build_catalogue(db, ["modland\tpub/a/space_debris.mod\tSpace Debris\tCaptain\n",
                                    "hvsc\tMUSICIANS/H/Hubbard/Commando.sid\tCommando\tRob Hubbard\n", "bad\n"])
        self.assertEqual(n, 2)
        st, _, body = pr.make_search({"catalogue_db": db})(Req(), q(q='hub "comm'))
        self.assertEqual(st, 200)
        self.assertEqual(body.decode().split("\t")[0], "hvsc")
        self.assertEqual(pr.make_search({"catalogue_db": db})(Req(), q(q=" "))[0], 400)

    def test_catalogue_file_non_utf8_line(self):
        # A Latin-1 byte in one exported row (seen on amigrabber: 0xfc) must not lose that row or garble UTF-8 rows.
        tsv = os.path.join(self.d, "catalogue.tsv")
        with open(tsv, "wb") as f:
            f.write(b"modland\tmodland:p/m\xfcller.mod\tm\xfcller\tx\nmodland\tmodland:p/\xc3\xa5.mod\t\xc3\xa5\ty\n")
        db = os.path.join(self.d, "catalogue.db")
        self.assertEqual(pr.build_catalogue_file(tsv, db), 2)
        st, _, body = pr.make_search({"catalogue_db": db})(Req(), q(q="m\u00fcller"))
        self.assertEqual((st, body.decode()), (200, "modland\tmodland:p/m\u00fcller.mod\tm\u00fcller\tx\n"))
        self.assertEqual(pr.make_search({"catalogue_db": db})(Req(), q(q="\u00e5"))[0], 200)

    def test_catalogue_file_from_export(self):
        # The `selecta-cli library export-catalogue` format: source, path, title, author; empty tags stay as fields.
        tsv = os.path.join(self.d, "catalogue.tsv")
        with open(tsv, "w", encoding="utf-8") as f:
            f.write("local\t/Music/x.mod\t\t\nmodland\tmodland:p/purple.xm\tpurple haze\tpurple\n")
        db = os.path.join(self.d, "catalogue.db")
        self.assertEqual(pr.build_catalogue_file(tsv, db), 2)
        out = subprocess.run([sys.executable, pr.__file__, "build-catalogue", tsv, db], capture_output=True, text=True)
        self.assertEqual((out.returncode, out.stdout), (0, "catalogue_rows=2\n"))
        self.assertFalse(os.path.exists(db + ".new"))
        st, _, body = pr.make_search({"catalogue_db": db})(Req(), q(q="purple"))
        self.assertEqual((st, body), (200, b"modland\tmodland:p/purple.xm\tpurple haze\tpurple\n"))

    def test_parse_flattens_and_keeps_demozoo_key_on_pi(self):
        got = {}
        doc = {"results": [{"title": "A\tB", "author": {"name": "X"}}, {"title": "C"}]}

        def fake_open(req, timeout):
            got["auth"] = req.headers.get("Authorization")
            return Resp(json.dumps(doc).encode())

        pr.urlopen = fake_open
        st, _, body = pr.make_parse({"demozoo_key": "zz"})(
            Req(), q(url="https://demozoo.org/api/v1/x", items="results", fields="title,author.name"))
        self.assertEqual(body, b"A B\tX\nC\t\n")
        self.assertEqual(got["auth"], "Token zz")

    def test_record_start_stop(self):
        procs = []

        class P:
            def __init__(self, args, **kw):
                self.args, self.alive = args, True
                procs.append(self)

            def poll(self):
                return None if self.alive else 0

            def terminate(self):
                self.alive = False

            def wait(self, timeout):
                return 0

        pr.popen = P
        start, stop = pr.make_record({"record_dir": self.d})
        start(Req(), q(artist="Jester/Sanity", title="Elysium"))
        self.assertTrue(procs[0].args[-1].endswith("Jester_Sanity - Elysium.flac"))
        self.assertIn("hw:CARD=STK1160,DEV=0", procs[0].args)  # card name, not an index that moves
        start(Req(), q(artist="B", title="C"))
        self.assertFalse(procs[0].alive)  # a new track ends the last file
        self.assertEqual(stop(Req(), q())[2], b"saved B - C.flac\n")
        self.assertEqual(stop(Req(), q())[2], b"idle\n")

    def test_scrobble_signs_lastfm_and_posts_listenbrainz(self):
        sent = []
        pr.urlopen = lambda req, timeout: (sent.append(req), Resp(b"{}"))[1]
        cfg = {"lastfm_api_key": "ak", "lastfm_secret": "s", "lastfm_session": "sk", "listenbrainz_token": "lb"}
        st, _, body = pr.make_scrobble(cfg)(Req(), q(artist="A", title="T", ts=100))
        self.assertEqual(st, 200)
        self.assertEqual(len(sent), 2)
        p = {"api_key": "ak", "artist": "A", "method": "track.scrobble", "sk": "sk", "timestamp": "100", "track": "T"}
        self.assertIn(hashlib.md5(("".join(k + p[k] for k in sorted(p)) + "s").encode()).hexdigest().encode(),
                      sent[0].data)
        self.assertEqual(json.loads(sent[1].data)["payload"][0]["listened_at"], 100)
        self.assertEqual(pr.make_scrobble({})(Req(), q(artist="A", title="T"))[0], 503)

    def test_tv_serves_only_hls_files(self):
        with open(os.path.join(self.d, "tv.m3u8"), "wb") as f:
            f.write(b"#EXTM3U")
        tv = pr.make_tv({"tv_dir": self.d})
        self.assertEqual(tv(Req(), "tv.m3u8"), (200, "application/vnd.apple.mpegurl", b"#EXTM3U"))
        self.assertEqual(tv(Req(), "../../etc/passwd")[0], 404)

    def test_missing_helper_binary_answers_http_error(self):
        def gone(a, **k):
            raise FileNotFoundError(2, "No such file", a[0])

        pr.run = gone
        routes, open_ = {}, {}
        pr.register({"features": "decode,covers"}, routes, open_)
        self.assertEqual(routes["/pcm"](Req(b"MOD"), q())[0], 415)
        self.assertEqual(routes["/cover"](Req(b"jpeg"), q(w=64))[0], 503)
        pr.popen = gone
        routes, open_ = {}, {}
        pr.register({"features": "record", "record_dir": self.d}, routes, open_)
        self.assertEqual(routes["/record/start"](Req(), q(name="a"))[0], 503)

        def slow(a, **k):
            raise subprocess.TimeoutExpired(a, k.get("timeout", 0))

        pr.run = slow
        routes, open_ = {}, {}
        pr.register({"features": "decode"}, routes, open_)
        self.assertEqual(routes["/pcm"](Req(b"MOD"), q())[0], 504)

    def test_register_only_enabled_features(self):
        routes, open_ = {}, {}
        pr.register({"features": "covers,scrobble"}, routes, open_)
        self.assertEqual(sorted(routes), ["/cover", "/scrobble"])
        self.assertEqual(open_, {})


class TvTest(unittest.TestCase):
    def test_pipeline_and_airplay_args(self):
        import amiga_tv
        args = amiga_tv.ffmpeg_args({"tv_dir": "/t", "tv_audio": "http://c/a.pcm"})
        self.assertEqual(args[-1], "/t/tv.m3u8")
        self.assertIn("h264_v4l2m2m", args)
        self.assertIn("http://127.0.0.1:8090/stream.mjpg", args)  # chains off camserver, never opens /dev/video0
        self.assertEqual(args[args.index("s16le") + 6], "http://c/a.pcm")
        self.assertEqual(args[args.index("-hls_segment_type") + 1], "fmp4")
        self.assertEqual(amiga_tv.atv_args({"tv_url": "http://p/tv/tv.m3u8"}, "Den")[-1], "play_url=http://p/tv/tv.m3u8")
        self.assertIn("/var/lib/selecta-pi/pyatv.conf", amiga_tv.atv_args({"tv_url": "u"}, "Den"))


if __name__ == "__main__":
    unittest.main()
