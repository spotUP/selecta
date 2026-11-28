# I1540-HANG hunt 4: YouTube double-click freeze (agent a24bf28b, 2026-11-28)

## Verdict

The red ctest `dui-youtube-dclick-stall` (ui_gap_ms_max 3400-4700 ms) was a harness artifact, not the product
freeze. No product code changed. Johan's real beach ball is NOT reproduced and NOT fixed.

## Method

Copied build/sdl Selecta.app to the session scratchpad, ad-hoc signed the copy with get-task-allow (build/sdl
untouched), ran the test script against the copy and ran `sample <pid> 6 5` during the stall.

## Stack during the stall (630 samples, 5 ms)

Main thread:

    333 pump_turn  (in Selecta) + 208
      327 sel_engine_pump_reads  (in libselecta_core.dylib) + 76
        sel_pal_sleep_ms -> nanosleep

Read thread at the same time:

    lib_read_main -> play_meta_run -> net_stream + 464 -> sel_live_head + 184 -> usleep   (331 samples)

## Cause

`apps/selecta/main.c:229`:

    if (clockless) (void)sel_engine_pump_reads(e, pump_sink, pump_ctx, 60000u); else (void)sel_engine_pump(e, pump_sink, pump_ctx);

The test ran `--output null`. The null output is clockless (`plugins/outputs/null/null.c:173`) unless
`SELECTA_NULL_PACED=1`. A clockless run waits in the shell pump for every posted read, up to 60 s
(`src/engine/engine.c:14437`), so scripted runs are deterministic. The 3 s fake yt-dlp head read therefore
blocked the main thread by design. The real app has a paced output and calls `sel_engine_pump`, which does not
wait. The existing stat already named the place: pump_ms_max=3122.

Second fault in the test: `ui_gap_ms_max <= 200` can never pass in a live window. `desk_wait`
(`plugins/ui/desktop/desktop_ui.c` ~21840) sleeps to the next second boundary when idle. A run with no click at
all reads ui_gap_ms_max=1000/1001.

## Measurements (signed copy, 3 s fake yt-dlp, double click on a YouTube row)

| Run | pump_ms_max | turn_ms_max | ui_gap_ms_max |
|---|---|---|---|
| clockless null (old test) | 3122 | - | 3400-4700 |
| SELECTA_NULL_PACED=1 (product pump path) | 4 | 15 | 1000 |
| no click, baseline | - | - | 1000/1001 |

On the paced path: plays=1, open-fail toast shown.

## Fix (test only)

`tests/dui/youtube_dclick_stall.cmake`:
- sets `SELECTA_NULL_PACED=1` (same pattern as `tests/dui/engine_thread_stall.py:63`);
- asserts `pump_ms_max <= 200` and `turn_ms_max <= 200` instead of `ui_gap_ms_max`.

Result on the signed copy: `youtube_dclick_stall_ok pump_ms_max=3 turn_ms_max=13`, rc=0.
The ctest in build/sdl was not run: it reads the main checkout's script, so it stays red until this branch is merged.
No build needed.

## What is left

- The real beach ball. A slow yt-dlp on the product pump path does not block the main thread. The three open
  suspects (stale play-meta, g_vid_lock, UI wait) were not hit in this scenario.
- Next step: sample a signed copy during Johan's real flow (coreaudio output, real yt-dlp, copy of the real
  db, video pane on). Recipe: copy Selecta.app, `codesign -s - --entitlements ent.plist` on a standalone copy of
  the binary, copy it back into the bundle copy, then `sample <pid> 6 5` at the click.
- Differences between the test and the real flow that stay untested: real audio output open, real yt-dlp
  process spawn and network, video decode (g_vid_lock), large library db.
