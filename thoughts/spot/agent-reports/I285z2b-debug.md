---
row: I285z2b
topic: why prewarm_hits=0 after NEXT in the scripted run
---

Cause: the script, not the C code. `OPEN youtube:<id>` sets `q_playing = 0` (cmd_OPEN, engine.c ~3971), and `prefetch_sync`
only computes a next entry while `q_playing != 0`, so no next-queue prefetch fired and no prewarm happened (second yt-dlp ran only at NEXT).
Adopt key is identical to the prewarm key: both come from net_station -> yt_play_url (same pipe string); not a suspect.

Proof (fake yt-dlp sleeping 3 s before first byte, script QUEUE_ADD a, QUEUE_ADD b, PLAY, 7 s, NEXT):
- prefetch on : prewarm_hits=1, second yt-dlp started 3 s into song a, script wall 15.47 s
- prefetch off: prewarm_hits=0, second yt-dlp started at NEXT,        script wall 17.84 s  (NEXT about 2.4 s faster)
Debug prints showed `DBGPF next=1 count=2` then `DBGPW key=youtube:bbbbbbbbbbb station=1` (removed again). No C change needed.

Remaining gap (not fixed, by design): a song started with OPEN (not from the queue) has no prefetched successor; search_pin still prewarms hits.

Tests (build/host, ctest -R): youtube-search PASS on branch; FAIL on main's build (stale binary of 24 Nov 02:50: "playlist hit row" missing).
dui-search-youtube FAILS on both at search_youtube.cmake:81 (YouTube chip over fan-out results); main's UI binary is dated 8 Nov, branch's 10:45 today, so not proven a code defect on either.
