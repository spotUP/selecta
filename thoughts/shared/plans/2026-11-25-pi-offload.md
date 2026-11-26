---
date: 2026-11-25
topic: Optional Raspberry Pi offload tier for Amiga Selecta (decode, TLS, sources, extras)
tags: [amiga, raspberry-pi, offload, tls, decode, relay, i1530]
status: draft
---

# Pi offload plan (I1530)

Source facts: `thoughts/shared/research/2026-11-25-pi-offload-inventory.md` (inventory, cites file:line).
Pi facts (Johan's setup): `thoughts/spot/agent-reports/I1522e-pi-grabber.md`.

## 0. Decisions (Johan 2026-11-25)

- Pi jobs: all four. Decode formats the Amiga struggles with, TLS proxy for web, online sources relay, web page shrink and render.
- Every Pi feature is optional. Selecta on Amiga works fully without a Pi. Each feature keeps its no-Pi path (AmiSSL, native player, local covers).
- Pi decode only for formats the Amiga struggles with. Native porting continues (RULES 4a, I1503A). A Pi route never replaces a native port row.
- "Struggles" is measured per CPU tier (020, 030, 040, 060): over about 70 percent CPU, over the RAM budget, or no native port yet. A 060 can play natively what a 020 sends to the Pi.
- Audio path: Pi decodes, streams PCM, Amiga plays it through AHI or Paula (existing output path).
- TLS proxy: a separate app in its own repo. Any Amiga program can use it (browsers, wget, Selecta). Selecta's Pi service uses it.
- Security: LAN only, no allowlist.
- Selecta https through the Pi is optional. With no Pi set, AmiSSL stays the path.
- Web tier: rewrite tier first (images converted and scaled, JS and CSS stripped, text mode), then full remote render (headless Chromium, page image plus click map).
- Extras, all optional: catalogue and search server, cover pre-scale and dither, record Amiga output to FLAC, scrobble and metadata.
- Discovery: Pi address in Settings, plus a Find button that sends one UDP broadcast and lists Pis that answer. No mDNS on 68k.
- Install: one install script for stock Raspberry Pi OS / Debian. It installs systemd units and asks which features to turn on.
- Daemons: two. `amiga-tls-proxy` (own repo, web and https for any Amiga program) and `selecta-pi` (decode stream, catalogue, covers, sources relay, record, scrobble). The grabber and TV path stay in Amiga-View (I1522e).

## 1. Shared base (all tracks)

- B1 Settings: one "Raspberry Pi helper" group in Selecta settings, all UIs (Mac shows it too, for parity; Mac can use the same Pi relay). Fields: address, port, shared key (reuse the ytrelay key model), per-feature toggles. Find button.
- B2 Discovery protocol: UDP broadcast `SELECTA-PI?` on one fixed port; Pi answers with name, version, feature list. Amiga side is one bsdsocket send plus a 1 s receive window.
- B3 Health and fallback: Selecta checks `/health` when a feature first needs the Pi and caches the result for the session. Pi down means the no-Pi path, with one status line, never an error dialog.
- B4 `selecta-pi` daemon skeleton: Python stdlib HTTP server like camserver.py, systemd unit, same shared key as ytrelay. Routes added per track.
- B5 Install script: `curl ... | sh`, installs packages (ffmpeg, yt-dlp, python3), units, feature choice. Lives in the selecta repo under `tools/pi/`.

## 2. Track A: decode the formats the Amiga struggles with

- A1 Measure first. Player cost table per tier: CPU percent and peak RAM for every player family on 020 and 060 (rig), plus the host-only families from inventory section 1 marked "no native port yet". Output: `thoughts/shared/research/<date>-amiga-player-cost.md`. This table drives the route, not a hand list.
- A2 Measure the Amiga link: bsdsocket TCP receive KB/s on Johan's real Replay and on a rig (inventory section 4 has only estimates). Needed for PCM rate choice.
- A3 Pi render service in `selecta-pi`: `/pcm/<path>?rate=&ch=` decodes with selecta-cli on the Pi (unverified that it builds on aarch64 Linux; first step is to build it). Output raw s16 big-endian PCM, so Paula and AHI need no byte swap on 68k.
- A4 Amiga Pi player: a small plugin that plays the PCM stream through the existing AHI / Paula output. LoadSeg plugin like every player (players loaded on demand).
- A5 Route rule in the engine: for a file whose format is over the tier limit or has no native port, and a Pi is set and healthy, open it through A4. Otherwise the current behaviour (native player, or "needs a native player" message).
- A6 PCM format default: 44.1 kHz 16-bit stereo (176 KB/s). If A2 measures under about 250 KB/s, fall back to 22.05 kHz, then mono. Picked as default; A2 numbers can change it.
- Seek, pause, subsong: the Pi stream takes a start position and subsong in the URL; seek reopens the stream.

## 3. Track B: TLS proxy and web (own repo)

- B-T1 Reuse check before code: evaluate existing proxies for old browsers (WebOne, Macproxy, WRP, Browservice) on the Pi. Record what each covers of tier 1 and tier 2. See question Q1.
- B-T2 Tier 1, rewrite proxy: the Amiga browser asks for `http://site/...`; the proxy fetches `https://site/...`, rewrites https links to http, converts images to GIF or JPEG at a max width, strips JS and CSS on request, offers a text mode. Works with IBrowse, AWeb, NetSurf as a plain http proxy.
- B-T3 Tier 2, remote render: headless Chromium on the Pi renders the page, serves a page image plus a click map (HTML image map), forwards clicks and form text.
- B-T4 Selecta use: when the Pi TLS feature is on, Selecta sends https fetches as http to the proxy (tls_gate picks it before AmiSSL). Covers I751b (https manifest), source sync over https (I1413 aminet INDEX), DeepSID / CSDb / Demozoo fetches, Chromecast TLS (I899) later.

## 4. Track C: sources and catalogue on the Pi

- C1 Run the yt-dlp relay on the Pi: the merged ytrelay (60c23a19) plus the I285p-P8 general relay (branch i285p-sources, not merged). Needs P8 merged first. Removes the Mac from the Amiga YouTube, SoundCloud, Bandcamp, Mixcloud path.
- C2 Catalogue and search server: SQLite FTS on the Pi over the full catalogue (Modland 516k rows, HVSC, Aminet). Amiga asks for pages of results, never holds the full index. Ties to I1521e (catalogue fit measurement): if the Amiga db fits, C2 is only for low RAM tiers.
- C3 Cover pre-scale and dither: Pi serves covers already scaled to the Amiga size and dithered to the screen palette (AGA 256, OCS 32, RTG true colour passes through). Removes JPEG decode from 68k.
- C4 Heavy parses on the Pi: thecatrave selector JSON (4.4 MB, I285r), Demozoo API (key stays on the Pi, 1 s pacing).

## 5. Track D: extras

- D1 Record Amiga output to FLAC: Pi records its audio input (Johan: STK1160 ALSA input; other users need some line in) when Selecta sends start/stop with track title. Files named by artist and title.
- D2 Scrobble and metadata: Amiga sends now-playing to the Pi over plain http; the Pi does the https calls (Last.fm, ListenBrainz) and metadata lookups. Keys stay on the Pi.
- D3 Apple TV from the Pi: already planned in I1522e (grabber, H.264, HLS, AirPlay). Not repeated here.

## 6. Order

1. A1 player cost table and A2 link speed (measure; nothing is routed without them).
2. B-T1 reuse check, then B-T2 tier 1 proxy (biggest win for any Amiga user, not only Selecta).
3. B1 to B5 shared base in Selecta and `selecta-pi`.
4. A3 to A6 decode stream for the first formats A1 marks as struggling.
5. B-T4 Selecta https through the Pi, C1 relay on the Pi.
6. C3 covers, C2 catalogue, C4 parses.
7. B-T3 remote render, D1 record, D2 scrobble.

## 7. Answers (Johan 2026-11-25)

- Q1 Tier 1 proxy: package existing proxies first (WebOne for rewrite, WRP for render). The own repo is installer, config and Amiga tuning. Own code only where they fail on IBrowse, AWeb or NetSurf.
- Q2 Repo: `spotUP/amiga-tls-proxy`, daemon of the same name.
- Q3 First row: A1 player cost table plus A2 link speed.
- Unverified: selecta-cli builds on aarch64 Linux; Pi has yt-dlp; real Replay NIC speed.
