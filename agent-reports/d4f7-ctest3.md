# d4f7 ctest3: youtube-video, dui-youtube-dclick-stall, dui-queue (diagnosis only)

Base: main 364d0b9a7, build/sdl binaries 2026-11-28 05:11, LastTest.log 05:18-05:20. No build, no edit, no re-run (the log was enough).
All three are test-side defects; no product regression found.

## 1. youtube-video (I285g-2 / YT-VIDEO-D4F7 case 7)

- Root cause: tests/net/youtube_video.cmake:144-150. The case 7 fake yt-dlp matches `*aaaaaaaaaaa*` (and the other ids) on
  EVERY call, not only the `-g` run. The audio pipe (plugins/shared/source/ytdlp.c:636 ytdlp_play_url, one-shot
  `yt-dlp ... -o - 'aaaaaaaaaaa'`; the warm resolver does not start because the fake is /bin/sh, ytdlp.c:288) also hits that
  branch, gets the meta text instead of the mod, so the open fails: `ERROR no_replayer "format=unknown youtube:aaaaaaaaaaa"`.
  The video lookup only starts after a replayer took the song (src/engine/engine.c:3616 video_start in the open path), so no
  video_url is ever published.
- Breaking commit: 3575c60cd (YT-VIDEO-D4F7, 11-27 20:05), which added case 7. Its report (agent-reports/d4f7-yt-video.md:21)
  says "youtube-video ctest not run". So it has failed since that commit was built; earlier failures tonight (step 6, slow -g)
  were the separate load-timing issue (agent-reports/d4f7-drill-hang.md).
- Fix (test-side): gate the id branches on " -g ", as the case 1-6 fake does (lines 30-38):

```
 case " $* " in
-  *aaaaaaaaaaa*) printf 'Daltone - Topic...'; echo '...id=atv'; exit 0;;
-  *mmmmmmmmmmm*) ...
-  *ddddddddddd*) ...
-  *ppppppppppp*) ...
+  *" -g "*)
+    case " $* " in
+      *aaaaaaaaaaa*) printf 'Daltone - Topic\\tDaltone\\tDu har ingen aning\\t228\\n'; echo 'https://rr1.example/videoplayback?id=atv'; exit 0;;
+      *mmmmmmmmmmm*) printf 'DaltoneMusic\\tNA\\tNA\\t233\\n'; echo 'https://rr1.example/videoplayback?id=omv'; exit 0;;
+      *ddddddddddd*) echo 'https://rr1.example/videoplayback?id=decoy'; exit 0;;
+      *ppppppppppp*) printf 'Some Uploader\\tNA\\tNA\\t200\\n'; echo 'https://rr1.example/videoplayback?id=plain'; exit 0;;
+    esac;;
 esac
 dd if='${SONG}' 2>/dev/null
```
  (`-g` is its own argv word: plugins/sources/youtube/youtube.c:572.) Unverified until a ctest run; the swap logic itself
  (Music videos search, 20 s length guard) has never run under the test.

## 2. dui-youtube-dclick-stall (I1540-HANG)

- Root cause: tests/dui/youtube_dclick_stall.cmake:40 expects a `searchrow 0 ... key=...aaaaaaaaaaa` dump line. With a
  single online scope picked (YouTube chip) the Search page draws online rows, dumped as
  `online_row <i> x y w h <key>` (plugins/ui/desktop/desktop_ui.c:11278), not `searchrow` (desktop_ui.c:11333, mixed results).
  The log shows the search worked: `online scope=youtube searches=1 rows=2 drawn=2` and
  `online_row 0 248 260 1404 48 youtube:aaaaaaaaaaa`.
- Breaking commit: 5901825fe (11-28 03:45), the commit that added the test; it never passed. The online_row layout dates from
  I406a (551d81da0, 10-31). The sibling tests/dui/search_online.cmake:84 already uses the online_row pattern.
- Fix (test-side), line 40-45:

```
-if(NOT "${found}" MATCHES "searchrow 0 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) key=[^\n]*aaaaaaaaaaa")
-  message(FATAL_ERROR "no searchrow 0 for the YouTube hit:\n${found}")
+if(NOT "${found}" MATCHES "online_row 0 (-?[0-9]+) (-?[0-9]+) ([0-9]+) ([0-9]+) youtube:aaaaaaaaaaa\n")
+  message(FATAL_ERROR "no online_row 0 for the YouTube hit:\n${found}")
```
  The x/y math below stays (MATCH_1..4 keep the same order). Unverified: the later live SDL step (double click on that online row
  -> double_clicks >= 1, gap <= 200 ms) has never run; if double_clicks stays 0, check that an online_row double click routes
  through the same dclick path as a searchrow.

## 3. dui-queue (desktop queue golden)

- Cause: stale golden, change intended. tests/golden/desktop/queue-rgba32-1280x800@1.hash was last blessed in ee0925bc4
  (11-20). The hash a629404af8da6d44 was already the result in the 02:57 triage (agent-reports/d4f7-ctest-triage.md:10), i.e.
  BEFORE tonight's 4441f63e5 (03:59, library db only), 56db0f7cf (04:18, tests only) and 5901825fe (03:45, test + SDL tokens):
  none of those changed the frame. The frame changes are the Queue-page-only features from 11-27:
  5f12cbeab (filter field on the Queue page, LIST-FILTERS-D4F7a, 21:14) and 88aae0520 (List / Grid / Cover Flow chooser,
  VIEWSW-D4F7, 22:41). The VIEWSW report (agent-reports/d4f7-viewsw.md:18) predicted exactly this golden change.
- Not a regression, by structure: every queue.cmake assertion before the hash (chooser `qviews`, filter, view switch keeps the
  hash) passed, line 254 is the last check; the other desktop rgba32 goldens with the sidebar (home, playlists, nowplaying)
  passed in the same run, so the sidebar Radios / Radio-chip changes (c47e74175, de1271ebb) do not move frames; the diff is
  Queue-page-local. Frame not viewed (no image opened).
- Fix (test-side, rebless): after one look at the frame,
  `cd build/sdl && SELECTA_GOLDEN_UPDATE=1 nice -n 19 ctest -j1 -R '^dui-queue$'` (queue.cmake:247 writes the new hash),
  then commit tests/golden/desktop/queue-rgba32-1280x800@1.hash with "Rebless the desktop queue golden for the filter field and
  view chooser". No rebuild needed (test-only).

## Builds

None needed: fixes 1 and 2 are .cmake edits (ctest re-reads them), fix 3 is a golden rebless with the existing binary.
