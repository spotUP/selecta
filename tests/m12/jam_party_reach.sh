#!/bin/sh
# I1544 jam-party-reach-live (design 2026-12-05-i1543-jam-party.md section 9 Reachability, section 8 Security). Usage:
#   jam_party_reach.sh <selecta> <selecta-cli> <workdir>
# The real shell (null audio output, no sound) hosts a Jam; curl is the guest. Checks: the page at the join link; a wrong
# token (one byte changed), a short and a long token all answer 404; a local path and a local source key are refused and
# the queue stays empty; a real modland key is added, the guest queue shows it "by" the guest name; the host plays it
# (STATUS state=playing, path of that song, position_ms moving). Exit 77 (ctest SKIP) when modland is unreachable.
SELECTA=$1
CLI=$2
WORK=$3
KEY="modland:Protracker/Virgill/1000-baud.mod"
rm -rf "$WORK"
mkdir -p "$WORK/cfg"
cd "$WORK" || exit 1
SELECTA_SOCKET=ctl.sock
export SELECTA_SOCKET

pid=
fail() {
    echo "FAIL: $*"
    tail -n 20 "$WORK/shell.out" 2>/dev/null
    [ -n "$pid" ] && kill "$pid" 2>/dev/null
    exit 1
}

curl -fsI --max-time 15 "https://modland.com/pub/modules/Protracker/Virgill/1000-baud.mod" >/dev/null 2>&1 || {
    echo "SKIP: modland unreachable"
    exit 77
}

echo "wait 90000" >keys.txt
"$SELECTA" --output null --config-dir "$WORK/cfg" --db "$WORK/lib.db" --start-dir "$WORK" --keys keys.txt >shell.out 2>&1 &
pid=$!
i=0
while [ ! -S "$SELECTA_SOCKET" ] && [ $i -lt 100 ]; do
    sleep 0.1
    i=$((i + 1))
done
[ -S "$SELECTA_SOCKET" ] || fail "socket never appeared"

"$CLI" send JAM_START >/dev/null || fail "JAM_START failed"
url=
i=0
while [ -z "$url" ] && [ $i -lt 50 ]; do
    url=$("$CLI" send STATUS | sed -n 's/^jam_url=//p')
    [ -n "$url" ] || sleep 0.2
    i=$((i + 1))
done
[ -n "$url" ] || fail "STATUS never showed jam_url"
# http://<lan ip>:<port>/j/<token> -> the same port on loopback
port=$(printf '%s' "$url" | sed -n 's|^http://[^:/]*:\([0-9]*\)/j/.*|\1|p')
token=$(printf '%s' "$url" | sed -n 's|.*/j/\([^/?]*\).*|\1|p')
[ -n "$port" ] && [ -n "$token" ] || fail "cannot parse join link: $url"
B="http://127.0.0.1:$port"
code() { curl -s -o /dev/null -w '%{http_code}' --max-time 10 "$@"; }
body() { curl -s --max-time 10 "$@"; }

[ "$(code "$B/j/$token")" = 200 ] || fail "page at the join link is not 200"

# Wrong token: one byte changed, a short and a long one, page and API alike: 404, never 401/403.
first=$(printf '%s' "$token" | cut -c1)
if [ "$first" = a ]; then other=b; else other=a; fi
bad="$other$(printf '%s' "$token" | cut -c2-)"
[ "$(code "$B/j/$bad")" = 404 ] || fail "one-byte-changed token page is not 404"
[ "$(code "$B/j/$bad/api/status")" = 404 ] || fail "one-byte-changed token API is not 404"
[ "$(code "$B/j/$(printf '%s' "$token" | cut -c1-8)/api/status")" = 404 ] || fail "short token is not 404"
[ "$(code "$B/j/${token}00/api/status")" = 404 ] || fail "long token is not 404"

# Join: the first API call with a name cookie sets the guest cookie.
gid=$(curl -si --max-time 10 -H "Cookie: jam_name=Anna%20B" "$B/j/$token/api/status" | tr -d '\r' | sed -n 's/^Set-Cookie: \(jam_gid=[^;]*\).*/\1/p')
[ -n "$gid" ] || fail "join answered no jam_gid cookie"
C="Cookie: jam_name=Anna%20B; $gid"

# Security: a bare path and a local source never reach the queue; a verb off the whitelist is refused.
body -H "$C" "$B/j/$token/api/add?key=%2Fetc%2Fpasswd" | grep -q '"error":"key"' || fail "bare path add not refused"
body -H "$C" "$B/j/$token/api/add?key=local:%2Fetc%2Fpasswd" | grep -q '"error":"key"' || fail "local source add not refused"
[ "$(code -H "$C" "$B/j/$token/api/play?key=$KEY")" = 404 ] || fail "verb play not refused"
"$CLI" send STATUS | grep -q '^queue_pos=0/0$' || fail "queue not empty after refused adds"

# A real modland key lands in the queue "by" the guest, and plays.
body -H "$C" "$B/j/$token/api/add?key=$KEY" | grep -q '^{}' || fail "add of $KEY not accepted"
body -H "$C" "$B/j/$token/api/queue?since=0" | grep -q '"by":"Anna B"' || fail "guest queue has no by Anna B"
"$CLI" send STATUS | grep -q '^queue_pos=[01]/1$' || fail "host queue does not hold the added song"
"$CLI" send PLAY >/dev/null || fail "PLAY failed"
i=0
ok=
while [ $i -lt 120 ]; do
    st=$("$CLI" send STATUS)
    pos=$(printf '%s\n' "$st" | sed -n 's/^position_ms=//p')
    if printf '%s\n' "$st" | grep -q '^state=playing$' && printf '%s\n' "$st" | grep -q '^path=.*1000-baud' && [ "${pos:-0}" -gt 500 ]; then
        ok=1
        break
    fi
    sleep 0.5
    i=$((i + 1))
done
[ -n "$ok" ] || fail "song did not play (position_ms>500): $(printf '%s\n' "$st" | grep -E '^(state|path|position_ms|last_play_error)=' | tr '\n' ' ')"

# End Jam: the old token no longer answers 200 (server closed or 404).
"$CLI" send JAM_END >/dev/null || fail "JAM_END failed"
sleep 0.5
[ "$(code "$B/j/$token/api/status")" != 200 ] || fail "old token still answers 200 after End Jam"

"$CLI" send QUIT >/dev/null
wait "$pid"
echo "jam-party-reach-live ok"
