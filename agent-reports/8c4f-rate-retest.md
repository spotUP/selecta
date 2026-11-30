# RETEST8-RATE-8C4F: rating marks clickable on every page; source-drill-enter stars=0

Agent a4f15b58, branch fix/8c4f-rate-retest, commit 84b7506b0. Design: I1388 / I1388L rating rows and MAC-RATING-PANEL-CLICK
(thoughts/spot/todos.md rows; no separate design doc section found under thoughts/ beyond the ledger).

## Fix 1: "i can still only rate in the middle column" (Mac build 8)

Cause: the Now Playing panel marks (`d->np_rate`) were hit-tested only in `desk_click`. `desk_pointer_view` returns
early for the Queue, Playlists, collection and song list pages, so `desk_click` never ran there and the panel marks were
dead. List-row marks already used `rate_row_pointer`, which runs first for every region.

Fix (plugins/ui/desktop/desktop_ui.c): new `rate_click` holds the shared click handling (I1388L double-click guard,
I1469 account prompt, `sel_uim_rate_line` + `desk_send_path`, slot update, redraw). `rate_row_pointer` now tests the
panel marks first (key = `song.path`, stars = `np_rating`), then the list rows; the old block in `desk_click` is gone.
Side effects: a panel double click no longer toggles the rating off (same as rows); panel clicks now count in `rate_clicks`.

Test: tests/dui/nowplaying.cmake, Queue-page run (`np_rate_run` takes an optional view). Against main's unfixed build
(Selecta 30 Nov 14:59) it fails: "on the Queue page ... fills 0 marks, want 4"; the Home click passes. Pass after the
fix is UNVERIFIED: worktree build was still queued (HEAVY WAIT 2) when the budget ran out.

## Fix 2: dui-source-drill-enter "raterow 0 stars=4"

Not reproduced. The test script run directly against main's build (Selecta 30 Nov 14:59) passed 4 of 4 times.
Either a later main commit already fixed it, or it is a timing flake. Hypothesis, unverified: engine.c `star_publish`
forgets batch keys on an epoch mismatch even when a RATE already refilled the slot to state 2 (starcache.c
`sel_star_fill`), so a page reread before the write commits publishes 0. Candidate fix: on mismatch forget only slots
still in state 1. Not applied without a reproduced failure.

## Not done / notes
- Twins: text UI and MUI not checked for the same page-dependent hit test.
- `np_like` heart click has the same desk_click-only path (likely dead on Queue etc.); out of scope.
- Resume: when scratchpad rate-retest.rc exists, run `nice -n 19 ctest -j2 --output-on-failure -R '^(dui-nowplaying|dui-source-drill-enter)$'`
  in the worktree build/sdl, then merge.
