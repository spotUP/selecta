# d4f7 ytfix (2026-11-28)

Commit 9153999eb (test-side only, no rebuild needed).

## youtube-video: PASS (log /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/y.log)
Engine was right. Manual CLI run: the omv URL is there from the second STATUS on. STATUS prints the state the
previous pump published; video_take (engine.c ~14328) runs in that pump, so the single STATUS of case 7 never saw it.
Fix: case 7 atv/plain scripts send STATUS twice.

## dui-youtube-dclick-stall: line 53 fixed, now FAILS at line 59 (log /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/d.log)
- Double click arrived: online line `plays=1`. online_click (desktop_ui.c ~13309) counts on_plays, not
  desktop double_clicks (only song rows/Songs page count that). Check now reads online plays>=1.
- Coords were fine: online_row 0 at 248,260 1404x48 exists in the sdl run.
- New real failure: ui_gap_ms_max=3868 (want <=200) with engine_thread=0 engine_pumps=0: the engine pumps on the
  UI thread (I1082f not landed) and something in the pump waits on the 3 s fake yt-dlp after the double click.
  Product bug (I1540-HANG proper), not test. Next: opus hunt which pump call blocks (audio pipe open of youtube:
  key, toast "download helper failed" shows the open failed after the 3 s).
