---
date: 2026-11-25
topic: Amiga limitations a Raspberry Pi 4 on the LAN could take over
tags: [research, amiga, raspberry-pi, relay, tls, players, offload]
status: draft
---
# Pi offload inventory (read-only, grep + small ranges; everything UNVERIFIED unless a measurement or code line is cited)

Pi facts: agent-reports/I1522e-pi-grabber.md (Pi 4B, Debian 13, STK1160 grabber, camserver.py on 127.0.0.1:8090, systemd user unit `/Users/spot/Code/Amiga-View/pi/amiga-cam.service`).

## 1. Players not on Amiga / only 060 / RAM-disabled
Source list: thoughts/spot/agent-reports/amiga-host-only-players.md (63 plugin dirs under `NOT SEL_AMIGA` in plugins/CMakeLists.txt; heuristic, no m68k compile). Ledger: I1503 (zxtune), I1503A (all players, todos.md:133,137). RULES 4a (RULES.md:13) says size/GPL are not exemption reasons; only a measured limit is, so none of these is a recorded exemption yet.
- Heavy / "needs rewrite" verdicts: zxtune (2-3.5 MB, 020 CPU "near or above 100 percent of 14 MHz", unmeasured, I421), openmpt (libopenmpt 141 MB source), furnace (12 MB), snsf/bsnes (3 MB), sid/libsidplayfp (Amiga uses native playsid.library, I434a), sunvox (I1503A-TP-sunvox, build pending).
- Needs C++ shim (pattern bbmp_ptk/bbmp_ay/pxtone): gme, ym, libvgm, adplug, tiatracker, goattracker (C++ reSID, "slow on 020"), about 40 bbmp_* engines.
- m68k blockers named: x87 long double (bbmp_berotracker, smufi, t0ast, playerpro), SSE2 (bbmp_darkwave), tmpfile (eupmini), fork (bbmp_wsr), dlopen (bbmp_psycle), pthread (bbmp_unitrk).
- C-only, just unwired: sndh/sc68, psgplay, mdxmini, kss, qsf, xmp, 98fmplayer, bbmp_kdm, bbmp_buzz.
- Pi angle: a Pi "render service" could decode any of these hosts-only formats to PCM/MP3 and serve it, as the YouTube relay does. This is a product decision against RULES 4a (Johan 2026-11-24 wants native plugins); only a measured limit would justify it. No 060/020 speed measurements for these players found in the files read (UNVERIFIED).
- Stereo width is a Mac-only exemption (RULES.md:19, I1504a), not offloadable (Paula direct).

## 2. Network features weak/missing on Amiga
- TLS/https: Amiga TLS goes through AmiSSL v5, user-installed, runtime-probed (src/library/net/tls_amissl.c:1-12, tls_gate.c). When missing, https mirrors are skipped. Verification always on; no insecure mode, so Chromecast (self-signed TLS 1.2, port 8009) cannot connect (I899 doc: thoughts/shared/research/2026-11-03-i899-amiga-tls.md). Cost: "a handshake step is minutes of CPU on a 68020 (measured by vtcon: about 12 s per step)" (tls_amissl.c:10-11). Pi could terminate TLS and expose plain http (I751b at todos.md:1395: https manifest URLs fail on SEL_NO_TLS builds; plan there is an http mirror on hippoplayer.se; a Pi relay is an alternative). DEViLBOX default base is http (todos.md:1471, I420).
- Existing relay: `selecta-cli ytrelay` (port 8285, LAN + shared key), serves /yt/<id>.mp3 and search via the youtube pipe + ffmpeg MP3; pref sources.youtube_relay; merged 60c23a19 (todos.md:78, I285i; design doc youtube design section 12). It runs on a Mac/host today, not the Pi. I285p-P8 generalises it to /s/<source>/<path>.mp3 and /s/<source>/search for SoundCloud, Bandcamp, Mixcloud, Vimeo, renames pref to sources.ytdlp_relay; on integration branch i285p-sources 8c4a0184, NOT built, NOT merged (todos.md:48). yt-dlp itself cannot run on the Amiga; the relay is the only path. Running the same relay on the Pi (Debian has python/yt-dlp/ffmpeg) removes the Mac dependency. UNVERIFIED that selecta-cli builds on the Pi.
- Search/metadata/covers: YouTube search, thumbnails, chapters, lyrics (design 2026-11-24-i285o-chapters-thumbs-lyrics.md), Bandcamp/Mixcloud scraped search (curl, HTML) all need https; Amiga has none unless via relay. Cover art for yt-dlp sources is P4 (row_art store, open). DeepSID/CSDb/Demozoo covers are https-only too (UNVERIFIED how Amiga fetches them).
- YouTube video: yt-dlp pipe + decode; I285g video (todos.md:109,71) targets host; Amiga video decode not found (UNVERIFIED). The Pi could transcode to low-res MJPEG/palette frames.
- AirPlay/Cast/TV: RAOP sender builds on Amiga (raop_sock_amiga.c); AES-CBC `et=1` infeasible on 020; pairing crypto 3-10 s (020) to 90 s SRP (EST); live H.264 not possible on 68k (thoughts/shared/research/2026-11-25-i1522b-amiga-tv.md:26,67-73). I1522e (todos.md:96) already plans the Pi: H.264 via h264_v4l2m2m, HLS, AirPlay sender, stored Apple TV pairing. Chromecast needs TLS client (see above): Pi could proxy.
- Source sync: aminet INDEX 7.3 MB over https drops midway (I1413); Modland sync was instant/empty on Amiga (I550, todos.md:1745) and ZX source sync failed (I582) - causes not read.
- OpenSubsonic, DLNA/UPnP, Plex (I1060, todos.md:1479): not checked for Amiga status (UNVERIFIED).

## 3. Other heavy Amiga work
- Catalogue fit, I1521e (todos.md:69; design thoughts/shared/designs/2026-11-25-i1521-source-browse.md section 7, lines 229-240): does Amiga library.db hold full Modland (516k rows; Mac db 891 MB), drill timings 68060/68020, RAM per window, All-sources query time, hvsc_credits/uadedb parse time. Not measured (open, rig). A Pi-hosted index/search endpoint (SQLite FTS) is a possible offload; Amiga would only fetch pages. UNVERIFIED.
- Cover decode/dither, visualizers: grep of todos.md found Mac cover work (I1386 viz_cover, I1473 rounded covers) and MUI covers (I1454/I1455) but no Amiga cover-decode or visualizer timing measurement. Pi could pre-scale/dither covers to palette bitmaps and serve them (idea only, UNVERIFIED need).
- Mix-ready services that make sense on a Pi: cover pre-scaling, thecatrave.com selector JSON (4.4 MB) parse (I285r, todos.md:56), Demozoo API (key server-side, 1 s pacing, memory demozoo-api-key).
- Analysis/similarity (F20, DEViLBOX) not read.

## 4. Amiga network facts
- Not recorded as a measurement. Only estimates: PCMCIA A1200 300-600 KB/s, Zorro more (i1522b-amiga-tv.md:76, EST, UNVERIFIED). Planned measurement M-D / R1: bsdsocket TCP send KB/s on 060 rig and Johan's Replay (design 2026-11-25-i1390b-tv-screen.md:91; i1522b:200). TLS pass line proposal: at least 60 KB/s on 020 (i899 doc). One host-side number: YouTube download 36 KB/s on Mac (I285f, todos.md:105; not Amiga).
- NIC/TCP stack on Johan's real Replay: not recorded in files read. Socket layer is bsdsocket via src/core/amiga/net.c (i1522b:30). Rigs are emulators (vtcon), so rig numbers would not reflect real NIC speed.

## 5. Existing Pi code
- /Users/spot/Code/Amiga-View/pi/camserver.py: Python stdlib HTTP server on 127.0.0.1:8090 (reached by SSH tunnel). Endpoints (do_GET, lines 445-470): /snapshot.png, /stream.mjpg (multipart MJPEG), /audio.pcm (s16le 48 kHz stereo from ALSA hw:CARD=STK1160), /health. Pipeline v4l2-ctl -> ffmpeg; 10 ms arecord periods. Copied from Up_Rough_Demo_System tools/amiga_cam.
- amiga-cam.service: systemd user unit, Restart=always; install is manual (scp + systemctl --user enable). Patched stk1160 module in pi/stk1160/ with install.sh.
- Pi is not in the control path (keys/mouse via Deskflow from Mac; reset via wasabid). No H.264, AirPlay or HLS code exists in Amiga-View (I1522e report items 4-6).
- Hosting: a second systemd user unit next to camserver (or new route) can host: yt-dlp relay (port 8285 clone), TLS-to-http proxy, cover pre-scaler, search index, player render service, TV/HLS/AirPlay encoder (I1522e). Python 3 + ffmpeg already present (UNVERIFIED for yt-dlp/pyatv/curl).
