#!/bin/sh
# I710bd: runs tests/m3/berotracker_seek.c on the 385 s song (drum'n'dream.brt, fetched by checksum); exit 77 = skipped (no network).
# usage: berotracker_seek.sh <berotracker_seek binary>
set -u
here=$(dirname "$0")
s=$("$here/fetch_fixture.sh" "https://modland.com/pub/modules/BeRoTracker/BeRo/drum%27n%27dream.brt" 5382325a43dcac0bc2ceb989577dca9b8467b621c30967b12d2ebd44e50f92a2 drum_n_dream.brt) || exit $?
exec "$1" "$s"
