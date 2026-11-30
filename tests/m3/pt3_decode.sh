#!/bin/sh
# I421a1: the Pro Tracker 3 replayer renders 30 s of a real .pt3 (committed fixture), reports its replayer name and a
# full frame count with non-zero energy, and refuses a truncated copy. I421a2: the whole song is exactly as long as
# ZXTune's render of the same file (11712 ticks of 882 frames at 44100 Hz; the loop wrap tick is not counted).
set -eu
cli=$1
f=$2
out=pt3_decode.wav
log=$("$cli" render "$f" --output "$out" --seconds 30 --rate 44100 2>&1) || { echo "render failed: $log"; exit 1; }
rp=$(printf '%s\n' "$log" | sed -n 's/.*replayer=\([^ ]*\).*/\1/p' | head -n 1)
frames=$(printf '%s\n' "$log" | sed -n 's/.*rendered_frames=\([0-9]*\).*/\1/p' | head -n 1)
[ "$rp" = "pt3" ] || { echo "replayer=$rp, want pt3: $log"; exit 1; }
[ "${frames:-0}" -ge 441000 ] || { echo "rendered_frames=$frames, want at least 10 s: $log"; exit 1; }
energy=$(tail -c +45 "$out" | od -An -v -td2 | awk '{for(i=1;i<=NF;i++){s+=($i<0?-$i:$i)}} END{print s+0}')
[ "$energy" -gt 0 ] || { echo "silent render"; exit 1; }
# 300 s is past the song end, so the render stops at the song length.
log=$("$cli" render "$f" --output pt3_full.wav --seconds 300 --rate 44100 2>&1) || { echo "full render failed: $log"; exit 1; }
full=$(printf '%s\n' "$log" | sed -n 's/.*rendered_frames=\([0-9]*\).*/\1/p' | head -n 1)
[ "${full:-0}" -eq 10329984 ] || { echo "song length rendered_frames=$full, want 10329984 (ZXTune): $log"; exit 1; }
rm -f pt3_full.wav
head -c 40 "$f" > pt3_trunc.pt3
if "$cli" render pt3_trunc.pt3 --output pt3_trunc.wav --seconds 2 --rate 44100 >/dev/null 2>&1; then
  echo "truncated .pt3 was accepted"; exit 1
fi
rm -f "$out" pt3_trunc.pt3 pt3_trunc.wav
echo "pt3_decode_ok frames=$frames full=$full energy=$energy"
