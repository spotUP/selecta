import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import json
import socket
import threading
import unittest
import urllib.error
import urllib.request

import selecta_pi as sp

CFG = {"name": "testpi", "key": "k3y", "features": "decode,covers"}


class PiTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sp.ROUTES["/dummy"] = lambda req, q: (200, "text/plain", b"ok")
        cls.srv = sp.make_server(CFG, 0)
        cls.port = cls.srv.server_address[1]
        threading.Thread(target=cls.srv.serve_forever, daemon=True).start()
        cls.udp = sp.start_discovery(CFG, cls.port, 0)

    @classmethod
    def tearDownClass(cls):
        cls.srv.shutdown()
        cls.udp.close()
        sp.ROUTES.pop("/dummy", None)

    def get(self, path, headers=None):
        req = urllib.request.Request("http://127.0.0.1:%d%s" % (self.port, path), headers=headers or {})
        try:
            with urllib.request.urlopen(req) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, b""

    def test_health_open(self):
        st, body = self.get("/health")
        self.assertEqual(st, 200)
        self.assertEqual(json.loads(body), {"name": "testpi", "version": sp.VERSION, "features": ["decode", "covers"]})

    def test_key(self):
        self.assertEqual(self.get("/dummy")[0], 403)
        self.assertEqual(self.get("/dummy?key=bad")[0], 403)
        self.assertEqual(self.get("/dummy?key=k3y")[0], 200)
        self.assertEqual(self.get("/dummy", {"X-Selecta-Key": "k3y"})[0], 200)
        self.assertEqual(self.get("/nope?key=k3y")[0], 404)

    def test_udp(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(2)
        port = self.udp.getsockname()[1]
        s.sendto(b"junk", ("127.0.0.1", port))
        s.sendto(b"SELECTA-PI?", ("127.0.0.1", port))
        data, _ = s.recvfrom(256)  # junk got no reply, so this is the answer to the probe
        s.close()
        self.assertEqual(data.decode(), "SELECTA-PI testpi %s %d decode,covers" % (sp.VERSION, self.port))


if __name__ == "__main__":
    unittest.main()
