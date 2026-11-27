"""selecta-pi-check.sh against a selecta_pi daemon on a test port with stub routes: every route OK, one line each,
and the key never shows up in the output."""
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import selecta_pi as sp

KEY = "s3cr3t-check-key"
SCRIPT = os.path.join(HERE, "selecta-pi-check.sh")


@unittest.skipUnless(shutil.which("curl") and shutil.which("sh"), "needs sh + curl")
class PiCheckTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="pi-check-")
        cls.rec = os.path.join(cls.tmp, "rec")
        os.makedirs(cls.rec)
        cls.conf = os.path.join(cls.tmp, "selecta-pi.conf")
        with open(cls.conf, "w") as f:
            f.write("name=testpi\nkey=%s\nfeatures=decode\nrecord_dir=%s\n" % (KEY, cls.rec))
        cls.mod = os.path.join(cls.tmp, "down.mod")
        with open(cls.mod, "wb") as f:
            f.write(b"M.K." * 64)
        ok = lambda req, q: (200, "text/plain", b"ok\n")

        def pcm(req, q):
            n = int(req.headers.get("Content-Length", "0"))
            body = req.rfile.read(n)
            return (200, "audio/L16", b"\0" * 882000) if body else (400, "text/plain", b"no body\n")

        def rec_stop(req, q):
            with open(os.path.join(cls.rec, "selecta-pi-check - test.flac"), "wb") as f:
                f.write(b"fLaC" + b"\0" * 100)
            return 200, "text/plain", b"saved\n"

        cls.saved = dict(sp.ROUTES), dict(sp.OPEN_PREFIXES)
        for p in ("/search", "/fetch", "/cover", "/parse", "/record/start", "/s/youtube/search"):
            sp.ROUTES[p] = ok
        sp.ROUTES["/pcm"] = pcm
        sp.ROUTES["/record/stop"] = rec_stop
        sp.ROUTES["/scrobble"] = lambda req, q: (503, "text/plain", b"no account\n")
        sp.OPEN_PREFIXES["/tv/"] = lambda req, path: (200, "application/vnd.apple.mpegurl", b"#EXTM3U\n")
        cfg = sp.load_config(cls.conf)
        cls.srv = sp.make_server(cfg, 0)
        cls.port = cls.srv.server_address[1]
        threading.Thread(target=cls.srv.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.srv.shutdown()
        sp.ROUTES.clear()
        sp.ROUTES.update(cls.saved[0])
        sp.OPEN_PREFIXES.clear()
        sp.OPEN_PREFIXES.update(cls.saved[1])
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def run_check(self, conf):
        base = "http://127.0.0.1:%d" % self.port
        env = dict(os.environ, SELECTA_PI_CONF=conf, SELECTA_PI_BASE=base, SELECTA_RELAY_BASE=base,
                   SELECTA_PI_MOD=self.mod, SELECTA_PI_RECORD_SECONDS="0")
        return subprocess.run(["sh", SCRIPT], env=env, capture_output=True, text=True, timeout=60)

    def test_all_ok_and_key_hidden(self):
        r = self.run_check(self.conf)
        lines = r.stdout.splitlines()
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertEqual(lines[-1], "fails=0")
        self.assertEqual(len(lines), 14)
        for line in lines[:-1]:
            self.assertRegex(line, r"^\[OK\] .+ http=\d{3} bytes=\d+")
        self.assertIn("[OK] /pcm down.mod 5 s http=200 bytes=882000", lines)
        self.assertNotIn(KEY, r.stdout + r.stderr)
        self.assertEqual(os.listdir(self.rec), [])  # the test FLAC is deleted

    def test_wrong_key_fails(self):
        bad = os.path.join(self.tmp, "bad.conf")
        with open(bad, "w") as f:
            f.write("key=wrong\nrecord_dir=%s\n" % self.rec)
        r = self.run_check(bad)
        self.assertGreater(r.returncode, 0)
        self.assertIn("[FAIL] /search?q=virgill http=403", r.stdout)
        self.assertNotIn("key=wrong", r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
