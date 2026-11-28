#!/usr/bin/env python3
"""Amiga picture on the Apple TV through the Pi (I1522e, plan 2026-11-25-pi-offload D3).

The Pi grabs the Amiga video (STK1160 on /dev/video0) and audio (its ALSA input) through camserver
(~/Code/Amiga-View/pi/camserver.py, 127.0.0.1:8090), which owns both devices and serves every viewer: this chains off
its /stream.mjpg (50 fields/s, 720x288 MJPEG) and /audio.pcm (s16le 48 kHz stereo), so Amiga-View keeps working.
H.264 on the Pi 4 hardware encoder (h264_v4l2m2m), AAC audio, fMP4 HLS with 1 s segments into tv_dir. selecta-pi
serves tv_dir at /tv/ with no key (feature "tv"), and pyatv's atvremote tells the Apple TV to play
http://<pi>:8731/tv/tv.m3u8 over AirPlay.

  amiga_tv.py start --atv AppleTV    start the pipeline, then ask the Apple TV to play it
  amiga_tv.py start                  pipeline only (HLS on the LAN, nothing sent to a TV)
  amiga_tv.py stop                   stop the pipeline (the Apple TV shows the stream end)
Settings come from /etc/selecta-pi.conf: tv_dir, tv_video (camserver MJPEG URL), tv_audio (camserver PCM URL),
tv_atv (Apple TV name), tv_url (default http://<this host ip>:8731/tv/tv.m3u8), tv_pyatv (pyatv credentials file,
default /var/lib/selecta-pi/pyatv.conf). Pairing, once, as the selecta-pi user (PIN shown on the TV):
  sudo -u selecta-pi atvremote --storage-filename /var/lib/selecta-pi/pyatv.conf --name AppleTV --protocol airplay pair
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


CAM = "http://127.0.0.1:8090"


def ffmpeg_args(cfg):
    out = cfg.get("tv_dir", "/run/selecta-pi/tv")
    # Wall-clock stamps on both camserver feeds keep picture and sound on one clock.
    return ["ffmpeg", "-nostdin", "-v", "error", "-y", "-fflags", "nobuffer",
            "-use_wallclock_as_timestamps", "1", "-f", "mpjpeg", "-i", cfg.get("tv_video", CAM + "/stream.mjpg"),
            "-use_wallclock_as_timestamps", "1", "-f", "s16le", "-ar", "48000", "-ac", "2",
            "-i", cfg.get("tv_audio", CAM + "/audio.pcm"),
            "-map", "0:v", "-map", "1:a",
            "-vf", "scale=720:576,format=yuv420p", "-r", "50",  # one field = one Amiga frame, shown 2x tall
            "-c:v", "h264_v4l2m2m", "-b:v", "4M", "-g", "50",
            "-c:a", "aac", "-b:a", "160k", "-af", "aresample=async=1",
            "-f", "hls", "-hls_time", "1", "-hls_list_size", "6", "-hls_segment_type", "fmp4",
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
    return ["atvremote", "--storage-filename", cfg.get("tv_pyatv", "/var/lib/selecta-pi/pyatv.conf"),
            "--name", name, "--protocol", "airplay", "play_url=" + url]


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
