#!/bin/sh
# I1392q: `library scan` over a folder holding genre_tagged.mp3 (ID3v2.3 TCON "Chiptune") and genre_tagged.flac (Vorbis
# GENRE "Demoscene") stores each genre in songs.genre at genre_prov 3, the file-tag rank. Reachability: the genre lines
# exist only when the scan tag reader ran (local.c scan_cover -> sel_scan_row.genre -> scan.c upsert).
# usage: scan_file_genre.sh <selecta-cli> <fixture-dir>
set -u
cli=$1
dir=$2
fail() { echo "FAIL: $*"; exit 1; }
root=$(mktemp -d "${TMPDIR:-/tmp}/sel-i1392q.XXXXXX")
trap 'rm -rf "$root"' EXIT
mkdir -p "$root/music"
cp "$dir/genre_tagged.mp3" "$dir/genre_tagged.flac" "$root/music/"
out=$("$cli" library scan --db "$root/lib.db" --dump "$root/music") || fail "scan failed"
echo "$out"
echo "$out" | grep -q '^genre=.*genre_tagged.mp3|Chiptune|3$' || fail "mp3 TCON not stored at rank 3"
echo "$out" | grep -q '^genre=.*genre_tagged.flac|Demoscene|3$' || fail "flac GENRE not stored at rank 3"
# A second scan keeps the genres (same rank replaces only with the same value).
out=$("$cli" library scan --db "$root/lib.db" --dump "$root/music") || fail "rescan failed"
n=$(echo "$out" | grep -c '|3$')
[ "$n" = 2 ] || fail "rescan genre rows at rank 3=$n (want 2)"
echo scan_file_genre_ok
