#!/bin/sh
# selecta-pi-check.sh - one-shot live check of every selecta-pi route (plan 2026-11-25-pi-offload sections 1, 2,
# B-T3, B-T4, C1-C4, D1, D2; rows I1530c-g, I1522e). Run on the Pi:  sudo sh ~/selecta-pi-check.sh
#
# Prints one line per route: "[OK] <route> http=NNN bytes=N" or "[FAIL] <route> http=NNN bytes=N <why>".
# No headers, no bodies. Exit code = number of FAIL lines.
#
# The shared key is read from the config into a shell variable and only ever reaches curl on stdin (curl -K -),
# so it is never echoed, never on a command line (ps), never in a log. Do not add set -x to this script.
#
# Overrides (the unit test uses these): SELECTA_PI_CONF, SELECTA_PI_BASE, SELECTA_RELAY_BASE, SELECTA_PI_MOD,
# SELECTA_PI_RECORD_SECONDS.
set -u
umask 077

CONF=${SELECTA_PI_CONF:-/etc/selecta-pi.conf}
BASE=${SELECTA_PI_BASE:-http://127.0.0.1:8731}
RELAY=${SELECTA_RELAY_BASE:-http://127.0.0.1:8285}
USER_HOME=$(getent passwd "${SUDO_USER:-$(id -un)}" 2>/dev/null | cut -d: -f6)
MOD=${SELECTA_PI_MOD:-${USER_HOME:-$HOME}/selecta-src/tests/m3/genre/down.mod}
REC_SECONDS=${SELECTA_PI_RECORD_SECONDS:-2}

if [ ! -r "$CONF" ]; then
    echo "[FAIL] config $CONF not readable (run with sudo)"
    exit 1
fi
K=$(sed -n 's/^key=//p' "$CONF" | head -n 1)
if [ -z "$K" ]; then
    echo "[FAIL] config has no key= line"
    exit 1
fi
REC_DIR=$(sed -n 's/^record_dir=//p' "$CONF" | head -n 1)
REC_DIR=${REC_DIR:-/var/lib/selecta-pi/recordings}

FAILS=0
OUT=$(mktemp)
trap 'rm -f "$OUT"' EXIT

# req <label> <url> <keymode: header|query|none> [extra curl args...]; sets CODE and BYTES, never prints.
# The URL and the key go to curl through its stdin config, so neither shows up in ps.
req() {
    label=$1 url=$2 mode=$3
    shift 3
    case $mode in
        query) sep='?'; case $url in *\?*) sep='&' ;; esac
               cfg=$(printf 'url = "%s%skey=%s"\n' "$url" "$sep" "$K") ;;
        header) cfg=$(printf 'url = "%s"\nheader = "X-Selecta-Key: %s"\n' "$url" "$K") ;;
        *) cfg=$(printf 'url = "%s"\n' "$url") ;;
    esac
    r=$(printf '%s\n' "$cfg" | curl -s -K - -o "$OUT" -w '%{http_code} %{size_download}' --max-time 120 "$@" \
        2>/dev/null) || true
    CODE=${r%% *}
    BYTES=${r##* }
    [ -n "$CODE" ] || CODE=000
    [ -n "$BYTES" ] || BYTES=0
}

# report <label> <pass 0|1> [why]
report() {
    if [ "$2" = 1 ]; then
        echo "[OK] $1 http=$CODE bytes=$BYTES"
    else
        echo "[FAIL] $1 http=$CODE bytes=$BYTES${3:+ $3}"
        FAILS=$((FAILS + 1))
    fi
}

# expect <label> <url> <keymode> <ok codes, space separated> [extra curl args...]: 200-class with a body passes.
expect() {
    label=$1 url=$2 mode=$3 codes=$4
    shift 4
    req "$label" "$url" "$mode" "$@"
    ok=0
    for c in $codes; do [ "$CODE" = "$c" ] && ok=1; done
    [ "$ok" = 1 ] && [ "$CODE" = 200 ] && [ "$BYTES" -eq 0 ] && ok=0
    report "$label" "$ok" "(want $codes)"
}

expect "/health" "$BASE/health" none 200
expect "key gate (no key)" "$BASE/search?q=virgill" none 403
expect "/search?q=virgill" "$BASE/search?q=virgill" header 200

if [ -r "$MOD" ]; then
    # 5 s at 44100 Hz stereo s16 = 882000 bytes
    req "/pcm" "$BASE/pcm?name=$(basename "$MOD")&rate=44100&ch=2&seconds=5" header \
        -X POST -H 'Content-Type: application/octet-stream' --data-binary "@$MOD"
    if [ "$CODE" = 200 ] && [ "$BYTES" -eq 882000 ]; then report "/pcm $(basename "$MOD") 5 s" 1
    else report "/pcm $(basename "$MOD") 5 s" 0 "(want 200 bytes=882000)"; fi
else
    CODE=000 BYTES=0
    report "/pcm" 0 "(test mod $MOD missing; set SELECTA_PI_MOD)"
fi

expect "/fetch https" "$BASE/fetch?url=https://www.example.com/" header 200
expect "/cover" "$BASE/cover?url=https://www.google.com/images/branding/googlelogo/2x/googlelogo_color_272x92dp.png&w=64&h=64&colors=16" header 200
expect "/parse" "$BASE/parse?url=https://api.github.com/repos/python/cpython/tags&fields=name" header 200

# D1 record: start, capture REC_SECONDS of the grabber input (nothing is played), stop, check the FLAC, delete it.
REC_FILE="$REC_DIR/selecta-pi-check - test.flac"
rm -f "$REC_FILE"
expect "/record/start" "$BASE/record/start?artist=selecta-pi-check&title=test" header 200
sleep "$REC_SECONDS"
req "/record/stop" "$BASE/record/stop" header
FLAC=0
[ -f "$REC_FILE" ] && FLAC=$(wc -c <"$REC_FILE" | tr -d ' ')
if [ "$CODE" = 200 ] && [ "$FLAC" -gt 0 ]; then
    echo "[OK] /record/stop http=$CODE bytes=$BYTES flac_bytes=$FLAC"
else
    echo "[FAIL] /record/stop http=$CODE bytes=$BYTES flac_bytes=$FLAC (want 200 and a non-empty FLAC)"
    FAILS=$((FAILS + 1))
fi
rm -f "$REC_FILE"

# D2 scrobble: 503 = gate works, no Last.fm account set; 200 = account set and now-playing sent.
expect "/scrobble gate" "$BASE/scrobble?artist=selecta-pi-check&title=test&now=1" header "200 503"

# I1522e TV: open route (the Apple TV fetches it); 404 means selecta-tv is not streaming.
expect "/tv/tv.m3u8" "$BASE/tv/tv.m3u8" none 200

# C1 sources relay (selecta-cli ytrelay), key in the query.
expect "ytrelay key gate (no key)" "$RELAY/s/youtube/search?q=virgill" none 403
expect "ytrelay /s/youtube/search?q=virgill" "$RELAY/s/youtube/search?q=virgill" query 200

K=
echo "fails=$FAILS"
exit "$FAILS"
