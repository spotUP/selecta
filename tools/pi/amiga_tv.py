#!/usr/bin/env python3
"""Amiga picture on the Apple TV through the Pi (I1522e, plan 2026-11-25-pi-offload D3).

The Pi grabs the Amiga video (USB grabber on /dev/video0, STK1160 class) and the audio (ALSA input), encodes H.264
on the Pi hardware encoder (h264_v4l2m2m) and writes HLS into tv_dir. selecta-pi serves tv_dir at /tv/ with no key
(feature "tv"), and pyatv's atvremote tells the Apple TV to play http://<pi>:8731/tv/tv.m3u8 over AirPlay.

  amiga_tv.py start --atv "Living Room"    start the grabber pipeline, then ask the Apple TV to play it
  amiga_tv.py stop                         stop the pipeline (the Apple TV shows the stream end)
Settings come from /etc/selecta-pi.conf: tv_dir, tv_video (/dev/video0), tv_audio (hw:1), tv_size (720x576),
tv_atv (Apple TV name), tv_url (default http://<this host ip>:8731/tv/tv.m3u8). Pairing: atvremote --id <atv>
--protocol airplay pair, once, by hand.
"""
import argparse
import os
import signal
import socket
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import selecta_pi  # noqa: E402

PIDFILE = "/run/selecta-pi/tv.pid"


def ffmpeg_args(cfg):
    out = cfg.get("tv_dir", "/run/selecta-pi/tv")
    return ["ffmpeg", "-v", "error", "-y",
            "-f", "v4l2", "-video_size", cfg.get("tv_size", "720x576"), "-i", cfg.get("tv_video", "/dev/video0"),
            "-f", "alsa", "-ac", "2", "-ar", "48000", "-i", cfg.get("tv_audio", "hw:1"),
            "-vf", "yadif,format=yuv420p",  # PAL grabbers deliver interlaced fields
            "-c:v", "h264_v4l2m2m", "-b:v", "4M", "-g", "50",
            "-c:a", "aac", "-b:a", "160k",
            "-f", "hls", "-hls_time", "2", "-hls_list_size", "5",
            "-hls_flags", "delete_segments+independent_segments",
            os.path.join(out, "tv.m3u8")]


def lan_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))  # no packet is sent; picks the LAN interface address
        return s.getsockname()[0]
    finally:
        s.close()


def atv_args(cfg, name):
    url = cfg.get("tv_url") or "http://%s:%d/tv/tv.m3u8" % (lan_ip(), selecta_pi.HTTP_PORT)
    return ["atvremote", "--name", name, "--protocol", "airplay", "play_url=" + url]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=("start", "stop"))
    ap.add_argument("--config", default=selecta_pi.CONFIG)
    ap.add_argument("--atv", default="")
    a = ap.parse_args()
    cfg = selecta_pi.load_config(a.config)
    if a.action == "stop":
        try:
            with open(PIDFILE) as f:
                os.kill(int(f.read()), signal.SIGTERM)
            os.unlink(PIDFILE)
        except (OSError, ValueError):
            print("amiga_tv: not running")
        return
    os.makedirs(cfg.get("tv_dir", "/run/selecta-pi/tv"), exist_ok=True)
    p = subprocess.Popen(ffmpeg_args(cfg), stdin=subprocess.DEVNULL)
    with open(PIDFILE, "w") as f:
        f.write(str(p.pid))
    name = a.atv or cfg.get("tv_atv", "")
    if name:
        subprocess.run(atv_args(cfg, name), check=False)
    else:
        print("amiga_tv: streaming; set tv_atv= or pass --atv to send it to an Apple TV")


if __name__ == "__main__":
    main()
