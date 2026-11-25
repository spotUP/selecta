#!/usr/bin/env python3
"""selecta-pi: optional Raspberry Pi helper for Selecta (plan 2026-11-25-pi-offload, B2/B4).

HTTP: GET /health (open), every other route needs the shared key as ?key=<k> (same model as
apps/selecta-cli/ytrelay.c) or the X-Selecta-Key header, else 403. LAN only.
UDP: datagram "SELECTA-PI?" on DISCOVERY_PORT is answered "SELECTA-PI <name> <version> <http port> <features>".
Feature routes are added to ROUTES by later tracks: ROUTES["/path"] = handler(request, query) -> (status, ctype, bytes).
"""
import argparse
import hmac
import json
import socket
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

VERSION = "0.1"
HTTP_PORT = 8731
DISCOVERY_PORT = 8732  # fixed UDP port the Selecta Find button broadcasts to
CONFIG = "/etc/selecta-pi.conf"
ROUTES = {}  # path -> handler(request, query); filled by pi_routes.register from the features in the config
OPEN_PREFIXES = {}  # path prefix -> handler(request, path); no key (the Apple TV fetches /tv/ itself)


def load_config(path):
    """key=value lines; '#' comments. Missing file gives an empty config (daemon still runs)."""
    cfg = {}
    try:
        with open(path, encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if line and not line.startswith("#") and "=" in line:
                    k, v = line.split("=", 1)
                    cfg[k.strip()] = v.strip()
    except OSError:
        pass
    return cfg


def features_of(cfg):
    return [f for f in cfg.get("features", "").split(",") if f]


def make_handler(cfg):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):  # never log the URL: it carries the key
            pass

        def _send(self, status, ctype, body):
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            if isinstance(body, (bytes, bytearray)):
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_header("Connection", "close")  # chunk iterator: streamed, length unknown
            self.end_headers()
            for chunk in body:
                self.wfile.write(chunk)

        def do_POST(self):
            self.do_GET()

        def do_GET(self):
            u = urlsplit(self.path)
            q = parse_qs(u.query)
            for prefix, open_handler in OPEN_PREFIXES.items():
                if u.path.startswith(prefix):
                    return self._send(*open_handler(self, u.path[len(prefix):]))
            if u.path == "/health":
                body = json.dumps({"name": cfg.get("name", socket.gethostname()), "version": VERSION,
                                   "features": features_of(cfg)}).encode()
                return self._send(200, "application/json", body)
            key = cfg.get("key", "")
            given = (q.get("key") or [self.headers.get("X-Selecta-Key", "")])[0]
            if not key or not hmac.compare_digest(given.encode(), key.encode()):
                return self._send(403, "text/plain", b"forbidden\n")
            handler = ROUTES.get(u.path)
            if handler is None:
                return self._send(404, "text/plain", b"not found\n")
            self._send(*handler(self, q))

    return Handler


def make_server(cfg, port):
    return ThreadingHTTPServer(("", port), make_handler(cfg))


def discovery_loop(sock, cfg, http_port):
    reply = "SELECTA-PI %s %s %d %s" % (cfg.get("name", socket.gethostname()).replace(" ", "_"), VERSION,
                                        http_port, ",".join(features_of(cfg)))
    while True:
        try:
            data, addr = sock.recvfrom(64)
        except OSError:
            return  # socket closed
        if data == b"SELECTA-PI?":
            sock.sendto(reply.encode(), addr)


def start_discovery(cfg, http_port, udp_port):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("", udp_port))
    threading.Thread(target=discovery_loop, args=(sock, cfg, http_port), daemon=True).start()
    return sock


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", default=CONFIG)
    ap.add_argument("--port", type=int, default=HTTP_PORT)
    ap.add_argument("--discovery-port", type=int, default=DISCOVERY_PORT)
    a = ap.parse_args()
    cfg = load_config(a.config)
    if not cfg.get("key"):
        raise SystemExit("selecta-pi: set key= in %s (install.sh generates one)" % a.config)
    import pi_routes
    pi_routes.register(cfg, ROUTES, OPEN_PREFIXES)
    start_discovery(cfg, a.port, a.discovery_port)
    make_server(cfg, a.port).serve_forever()


if __name__ == "__main__":
    main()
