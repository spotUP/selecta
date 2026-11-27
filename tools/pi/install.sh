#!/bin/sh
# Install selecta-pi on Raspberry Pi OS / Debian. Run as root, from this directory. Safe to rerun.
# Usage: sudo sh install.sh [--features decode,catalogue,...]   (no flag: ask yes/no per feature)
set -eu
# sudo keeps the caller's umask (077 on some setups): installed files must stay readable by selecta-pi.
umask 022

ALL="decode tls catalogue covers sources record scrobble tv"
CONF=/etc/selecta-pi.conf
FEATURES=""
GIVEN=0
if [ "${1:-}" = "--features" ]; then
    FEATURES=${2:-}
    GIVEN=1
fi
[ "$(id -u)" = 0 ] || { echo "run as root (sudo sh install.sh)" >&2; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)

# yt-dlp: the Debian 12 package is old and breaks as sites change, so use the upstream single
# binary (needs only python3). Rerun the script to update it.
apt-get update
apt-get install -y python3 ffmpeg curl ca-certificates sqlite3 pipx
curl -fsSL https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp -o /usr/local/bin/yt-dlp
chmod 755 /usr/local/bin/yt-dlp

id selecta-pi >/dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin selecta-pi
# The unit adds these via SupplementaryGroups; the amiga_tv.py CLI (sudo -u selecta-pi) needs them too.
usermod -aG audio,video selecta-pi
mkdir -p /opt/selecta-pi
cp "$HERE/selecta_pi.py" "$HERE/pi_routes.py" "$HERE/amiga_tv.py" /opt/selecta-pi/
cp "$HERE/selecta-pi.service" "$HERE/selecta-tv.service" /etc/systemd/system/
# cp keeps the mode of files an earlier run made under umask 077, so set it explicitly.
chmod 755 /opt/selecta-pi
chmod 644 /opt/selecta-pi/*.py /etc/systemd/system/selecta-pi.service /etc/systemd/system/selecta-tv.service

# Keep an existing config (and its key) unless --features was given.
if [ -f "$CONF" ] && [ "$GIVEN" = 0 ]; then
    echo "keeping $CONF"
else
    KEY=$(sed -n 's/^key=//p' "$CONF" 2>/dev/null || true)
    [ -n "$KEY" ] || KEY=$(head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n')
    if [ "$GIVEN" = 0 ]; then
        for f in $ALL; do
            printf 'Enable %s? [y/N] ' "$f"
            read -r ans </dev/tty || ans=n
            case $ans in y|Y|yes) FEATURES="${FEATURES:+$FEATURES,}$f" ;; esac
        done
    fi
    # Other settings (record_device, tv_dir, ...) survive a rerun with --features.
    (umask 077; { printf 'name=%s\nkey=%s\nfeatures=%s\n' "$(hostname)" "$KEY" "$FEATURES"
        [ -f "$CONF" ] && grep -v '^\(name\|key\|features\)=' "$CONF" || true; } >"$CONF.new")
    mv "$CONF.new" "$CONF"
    chown selecta-pi "$CONF"
fi

# tv: pyatv gives atvremote (AirPlay play_url); pair once by hand: atvremote --id <atv> --protocol airplay pair
case ",$(sed -n 's/^features=//p' "$CONF")," in *,tv,*)
    PIPX_HOME=/opt/pipx PIPX_BIN_DIR=/usr/local/bin pipx install pyatv || echo "pyatv install failed; tv needs it" >&2
    # pyatv 0.18.0 pairing breaks on srptools 2.0 (SRPClientSession takes one positional argument there)
    PIPX_HOME=/opt/pipx PIPX_BIN_DIR=/usr/local/bin pipx inject --force pyatv 'srptools<2' || echo "srptools pin failed; pairing may break" >&2
    chmod -R go+rX /opt/pipx 2>/dev/null || true
    TV=1 ;;
esac

# sources (plan C1): the yt-dlp relay is selecta-cli ytrelay on port 8285 with the same shared key. It needs a
# selecta-cli built for this Pi (aarch64 Linux build unverified), installed as /usr/local/bin/selecta-cli.
case ",$(sed -n 's/^features=//p' "$CONF")," in *,sources,*)
    if [ -x /usr/local/bin/selecta-cli ]; then
        KEY=$(sed -n 's/^key=//p' "$CONF")
        printf '[Unit]\nDescription=Selecta yt-dlp relay\nAfter=network-online.target\n\n[Service]\nUser=selecta-pi\nExecStart=/usr/local/bin/selecta-cli ytrelay --port 8285 --key %s\nRestart=on-failure\n\n[Install]\nWantedBy=multi-user.target\n' "$KEY" >/etc/systemd/system/selecta-ytrelay.service
        chmod 600 /etc/systemd/system/selecta-ytrelay.service
        systemctl daemon-reload
        systemctl enable --now selecta-ytrelay
    else
        echo "sources: copy a Pi build of selecta-cli to /usr/local/bin/selecta-cli, then rerun" >&2
    fi ;;
esac

# catalogue (plan C2): /search reads /var/lib/selecta-pi/catalogue.db, built from a catalogue.tsv placed next to
# this script (on the Mac: selecta-cli library export-catalogue --db library.db --out catalogue.tsv).
case ",$(sed -n 's/^features=//p' "$CONF")," in *,catalogue,*)
    if [ -f "$HERE/catalogue.tsv" ]; then
        install -d -o selecta-pi -m 755 /var/lib/selecta-pi
        python3 /opt/selecta-pi/pi_routes.py build-catalogue "$HERE/catalogue.tsv" /var/lib/selecta-pi/catalogue.db
        chown selecta-pi /var/lib/selecta-pi/catalogue.db
        chmod 644 /var/lib/selecta-pi/catalogue.db
    else
        echo "catalogue: copy a catalogue.tsv (selecta-cli library export-catalogue) next to install.sh, then rerun" >&2
    fi ;;
esac

systemctl daemon-reload
systemctl enable selecta-pi
systemctl restart selecta-pi
# tv: HLS stream from the camserver feed (needs amiga-cam running); restart picks up a new amiga_tv.py.
if [ "${TV:-0}" = 1 ]; then systemctl enable selecta-tv; systemctl restart selecta-tv; fi
# Never print the key: install logs get pasted around. Read it with: sudo sed -n 's/^key=//p' /etc/selecta-pi.conf
echo "selecta-pi running; key written to $CONF (root only)"
