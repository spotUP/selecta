# d4f7 stall hunt: dui-youtube-dclick-stall ui_gap_ms_max=3868 (I1540-HANG)

2026-11-28, main 246d8ddbf. Verdict: CAUSE NOT FOUND within budget. No fix committed. No build run.

## Ruled out from the code (main 246d8ddbf line numbers)
- UI side: online_click (plugins/ui/desktop/desktop_ui.c ~13309) only calls desk_play_context; no spawn/waitpid/source/live call
  anywhere in plugins/ui/desktop, apps/selecta, src/uim except a WNOHANG reap (desktop_ui.c:2289).
- OPEN of youtube:<id>: begin_song_run (engine.c:3879) gates on play_meta_ready, which posts play_meta_run on rd_play
  (engine.c:3704); net_station + net_stream + head read run there (3734/3743). read_song (2585) takes pm->net (net_done) and only
  runs net_station/net_stream inline when pm is NULL (no library). The test runs with --db, so the inline path should not run.
- The "download helper failed" toast comes from report_open_failed (engine.c:3215, SEL_LIVE_PIPE_FAILED): the 3 s fake failed in
  sel_live_head on rd_play, as expected.
- Prewarm (stream_prewarm/pw_run, engine.c:4097-4125) runs on rd_pw; g_pw_lock users (stream_open.c:1031-1078) are all off-pump
  except sel_live_prewarm_clear in destroy.
- video_stop/video_start (engine.c:2400-2465) no longer join a running lookup (9e266e3d4 is on main).
- lib_read_post/take (engine.c:5916-5945) never wait on a running thread; lib_read_end spins only in destroy.

## Not ruled out (next hunt, in order)
1. Measure, not read: `sample` on the SDL run returned an empty call graph (sandbox, no task_for_pid). Run the test outside the
   sandbox with `sample <pid> 5` during the 3 s window, or add a per-pump command timer to the --stats trace, to get the blocking
   frame directly.
2. sel_live_close on the pump (engine.c:2043 slot reclaim, 3204 drop_song, 3468, 3795 play_meta_free_module via play_meta_publish/
   play_meta_drop): it joins the pipe reader; pipe_download (stream_open.c:618-680) waitpid()s the child after stop. If any of
   these closes a still-running yt-dlp pipe whose reader is not killed (failed==0 path), the pump waits for the 3 s sleep.
3. The SDL test-token timing (D/U `@ms` tokens, backend_sdl.c:163) counted as a UI gap: check whether a timed token waits in the
   backend wait and lands in ui_gap_ms_max (apps/selecta/main.c).
4. read_song inline net path if play_meta_find misses (pm path key differs from the OPEN key, e.g. local: prefix or best-source
   redirect): then net_station + net_stream run on the pump (engine.c:2612, 2640) and block for the whole yt-dlp run.

Violated invariant (whichever it is): no blocking I/O or child wait on the UI-thread pump (engine_thread=0, I1082f not landed).

## Build/test for the owner (none run here)
~/.claude/bin/buildq --purpose "d4f7: dclick stall fix" --result /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/d4f731cc-24ca-4c4f-a27c-27dfa5569281/scratchpad/stall.rc -- nice -n 19 cmake --build build/sdl -- -j3
then: ctest -R '^dui-youtube-dclick-stall$' (only after a fix lands; nothing to build now).
