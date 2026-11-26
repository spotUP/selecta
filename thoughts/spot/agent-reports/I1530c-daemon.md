I1530c-daemon (B2 Pi side, B4, B5): commit f087aff6, merged f96e63c2, worktree and branch removed, no scratch.
- Files: tools/pi/{selecta_pi.py,test_selecta_pi.py,selecta-pi.service,install.sh,README.md}.
- Test: `nice -n 19 python3 -m unittest tools/pi/test_selecta_pi.py` 3 tests OK (health, key 403/200/404, UDP reply).
- Ports: HTTP 8731, UDP discovery 8732 (constants in selecta_pi.py). Reply: `SELECTA-PI <name> <version> <http port> <features>`.
- Key model (as ytrelay.c): shared key as ?key=<k> (also X-Selecta-Key header), 403 otherwise, /health open; constant-time compare; URL never logged.
- install.sh: sh -n and shellcheck clean. yt-dlp = upstream binary to /usr/local/bin (Debian 12 package is stale).
- Unverified: not run on a real Pi; install.sh never executed (apt, useradd, systemctl paths); systemd unit untested; broadcast reception on LAN untested. Feature routes empty (ROUTES dict).
