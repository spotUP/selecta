---
date: 2026-11-25
topic: Reuse check for amiga-tls-proxy (WebOne tier 1, WRP tier 2, Macproxy and Browservice compared), plan B-T1
tags: [research, pi-offload, tls-proxy, webone, wrp, amiga]
status: draft
---

# TLS proxy reuse check (I1530b, plan section 3 B-T1)

Sources: GitHub repo pages, GitHub releases API, WebOne wiki (Linux installation, Compatibility list), WebOne issue 13. Nothing installed or run; all "works on X" claims below are from docs, UNVERIFIED on a Pi or on IBrowse/AWeb/NetSurf.

## Comparison

| | WebOne | WRP | Macproxy Plus | Browservice |
|---|---|---|---|---|
| License | Custom BSD-style 3-clause plus a clause: users of services built on it must be told about traffic changes and security risks. Redistribution OK with notice. | Apache-2.0 | BSD-3-Clause | MIT |
| Language | C#, .NET 10 runtime | Go, drives Chrome/Chromium via chromedp | Python (flask-style proxy.py, venv script) | C++ on CEF |
| Pi aarch64 | Release assets `linux-arm64.deb` and `.rpm` (also armhf). Needs .NET 10 runtime (Debian needs Microsoft apt repo; Raspberry Pi OS = Debian) | Release assets `linux_arm64` .deb/.rpm/.apk/.tar.gz. Needs chromium from apt | Not stated; pure Python so should run | AppImage for aarch64 and armhf; has exec-format problems on some distros |
| Last release | v0.19.0, 2026-10-22 (3 releases in 5 months) | 4.14.1, 2026-11-24 (3 releases in one day) | no release dates seen; 242 commits | v0.9.12.2, 2026-02-09, declared unmaintained |
| Fit | Tier 1 | Tier 2 | Neither (site-specific extensions, not a general rewriter) | Tier 2 alternative, but needs client JavaScript: not usable on Amiga browsers |

## WebOne (tier 1 rewrite)

- Covers: https to http (decrypts, cipher downgrade), charset conversion, on-the-fly image conversion (PNG/WebP to GIF/JPEG via ImageMagick `convert`), text patching of HTML/JS/XML through "sets of edits" (regex rules in config; this is how JS/CSS strip and link rewrite are done), redirect dead URLs to Web Archive, FTP. Video/YouTube optional (ffmpeg, yt-dlp).
- Not described in the docs I read: a dedicated text-only mode, built-in image scaling beyond ImageMagick args. Both are doable through edit rules and the converter command line, UNVERIFIED.
- Install: `.deb` installs a systemd unit `webone`, config `/etc/webone.conf`, drop-ins `/etc/webone.conf.d/*.conf` (override, survive upgrades), default port 8080, log `webone.log`. Dependencies: ImageMagick required, ffmpeg/yt-dlp optional (use `--no-install-recommends`).
- Amiga history: wiki Compatibility list rates IBrowse 2.4 "Bad": image conversion fails, issue 13 (open): "Idle process killed" when converting PNG/JPG to GIF with IBrowse User-Agent, first conversion works, later ones fail with incomplete images (reported on the Windows build). AWeb and NetSurf: no entries anywhere. IBrowse 3.0a is current and supports TLS 1.3 itself, so IBrowse 3 may not need a proxy for https at all (worth checking before relying on it).
- Risk: .NET 10 on a Pi is a large runtime (hundreds of MB) and a single maintainer-team project; the license clause needs a notice in the installer output.

## WRP (tier 2 render)

- Covers: renders a page in headless Chrome and returns GIF/PNG/JPG with an image map (ISMAP clicks), keystroke and form text input, simple-HTML mode for articles, HTTP proxy mode (re-added 4.10), VNC mode, `-profile` for sessions. Flags: `-l`, `-m ismap|html`, `-t gif|png|jpg`, `-g WxHxC` geometry and colours, `-d` dither, `-q` JPEG quality, `-h` headless, `-b` browser path, `-s` render delay.
- Client need: forms and ISMAP only (Mosaic 2.0 level), so IBrowse, AWeb and NetSurf all qualify on paper. Palette GIF with small geometry suits OCS/AGA screens.
- Known issues (upstream): pages cut off, headless detection by sites, login persistence. Nothing about IBrowse, AWeb, NetSurf: UNVERIFIED on all three.
- Install: tar.gz or deb for arm64, plus `apt install chromium`; no unit shipped as far as I saw, so the installer writes one.

## Macproxy Plus and Browservice (comparison only)

- Macproxy: BSD-3, Python, `config.py` with `ENABLED_EXTENSIONS`; extensions are per-site (NPR text, Reddit dithered, Wayback). No generic https bridge or rewriter was documented. Not a fit; its text-site extensions could be an idea for a later text tier.
- Browservice: MIT, good Pi support, but unmaintained and its client is a JavaScript app, which IBrowse 2.x/AWeb/NetSurf cannot run. Reject.

## Recommendation

Adopt the plan answer: WebOne for tier 1, WRP for tier 2. Both ship arm64 debs and are actively released. Do not fork either; the repo `spotUP/amiga-tls-proxy` holds installer, config and Amiga tuning plus a test harness. Gate before committing to WebOne: a rig or real-Amiga check that IBrowse 2.x, AWeb and NetSurf can fetch an https page and a converted GIF twice in a row (issue 13 reproduces). If it fails and cannot be tuned by config, tier 1 gets own code (see gaps).

## Install recipe outline (installer script, Raspberry Pi OS 64-bit, run as root)

1. Preflight: arch is aarch64, Debian 12/13, free disk, ports 8080 (WebOne) and 8081 (WRP, pick one) free.
2. Packages: `apt install imagemagick chromium` (ffmpeg and yt-dlp skipped; WebOne installed with `--no-install-recommends`).
3. .NET: add Microsoft apt repo, `apt install dotnet-runtime-10.0` (check availability on arm64 Debian 12/13 first, UNVERIFIED).
4. Download pinned release `.deb` files for WebOne (linux-arm64) and WRP (linux_arm64) from GitHub with checksum check; `apt install ./x.deb`.
5. Config files written by the installer:
   - `/etc/webone.conf.d/50-amiga.conf`: port, HTTPS to HTTP conversion, User-Agent matching rules for IBrowse/AWeb/NetSurf, edit rules to strip JS/CSS and rewrite https links, image convert to GIF/JPEG with max width and colour count for Amiga screens.
   - `/etc/default/wrp` (or the unit's `ExecStart`): `-l :8081 -m ismap -t gif -g 640x480x16 -d <dither> -h -b /usr/bin/chromium`.
6. systemd: `webone.service` from the deb (enable, add drop-in for resource limits `MemoryMax`, `Nice`); `wrp.service` written by the installer, `User=amiga-tls-proxy`, `Restart=on-failure`, `ProtectSystem=strict`, own `-profile` dir under `/var/lib/amiga-tls-proxy`.
7. Selecta side: the Pi helper (I1530c) advertises both ports through UDP Find; a health check URL per tier; uninstall script removes units, drop-ins, user.
8. Print the WebOne traffic-modification notice (license clause).

## Gaps needing own code

- Fix or work around WebOne issue 13 (image conversion on repeat requests) if it reproduces on Pi: a small converter wrapper script (ImageMagick `convert` with timeout) set as the converter command, or a tiny caching image front end.
- AWeb and NetSurf rules: no upstream knowledge; need User-Agent profiles and a test matrix on rig.
- Text-only tier (strip to plain text, wrap to 80 columns): not documented in WebOne; edit rules may do it, otherwise a small own filter (or WRP html mode, which may suffice).
- A single front door: one port that routes tier 1 versus tier 2 per URL/user choice, plus health endpoint for the Selecta fallback logic.
- Installer, version pinning, upgrade and uninstall, rig test harness.
- Check IBrowse 3 native TLS first: if it works, tier 1 is for AWeb/older IBrowse only.
