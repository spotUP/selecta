# selecta-pi

Optional Raspberry Pi helper for Selecta. Selecta works fully without it.

Install on Raspberry Pi OS / Debian 12:

    sudo sh install.sh                       # asks yes/no per feature
    sudo sh install.sh --features decode,covers

Features: decode, catalogue, covers, sources, record, scrobble. The script installs python3, ffmpeg and
yt-dlp, copies the daemon to /opt/selecta-pi, writes /etc/selecta-pi.conf (name, key, features) and enables
the `selecta-pi` systemd unit. Rerun to update; an existing config and key are kept unless `--features` is given.
The key is not printed; read it with `sudo sed -n 's/^key=//p' /etc/selecta-pi.conf` and enter it in Selecta settings.
With the `tv` feature the `selecta-tv` unit streams the camserver feed as HLS on /tv/ (`amiga_tv.py start/stop`).

Ports: HTTP 8731 (`--port`), UDP discovery 8732. `GET /health` is open; all other routes need `?key=<key>`
(or header `X-Selecta-Key`). LAN only. Feature routes are not implemented yet (plan 2026-11-25-pi-offload).

Catalogue (`/search`): on the Mac run `selecta-cli library export-catalogue --db library.db --out catalogue.tsv`,
copy catalogue.tsv next to install.sh on the Pi and rerun install.sh; it builds /var/lib/selecta-pi/catalogue.db
(`python3 pi_routes.py build-catalogue <tsv> <db>`). Without it `/search` answers 503.

Test: `cd tools/pi && nice -n 19 python3 -m unittest test_selecta_pi.py`
