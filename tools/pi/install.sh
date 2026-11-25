#!/bin/sh
# Install selecta-pi on Raspberry Pi OS / Debian. Run as root, from this directory. Safe to rerun.
# Usage: sudo sh install.sh [--features decode,catalogue,...]   (no flag: ask yes/no per feature)
set -eu

ALL="decode catalogue covers sources record scrobble"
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
apt-get install -y python3 ffmpeg curl ca-certificates
curl -fsSL https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp -o /usr/local/bin/yt-dlp
chmod 755 /usr/local/bin/yt-dlp

id selecta-pi >/dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin selecta-pi
mkdir -p /opt/selecta-pi
cp "$HERE/selecta_pi.py" /opt/selecta-pi/
cp "$HERE/selecta-pi.service" /etc/systemd/system/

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
    umask 077
    printf 'name=%s\nkey=%s\nfeatures=%s\n' "$(hostname)" "$KEY" "$FEATURES" >"$CONF"
    chown selecta-pi "$CONF"
fi

systemctl daemon-reload
systemctl enable selecta-pi
systemctl restart selecta-pi
echo "selecta-pi running. Shared key (enter it in Selecta settings): $(sed -n 's/^key=//p' "$CONF")"
