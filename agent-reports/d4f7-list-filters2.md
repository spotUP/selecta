LEDGER PROOF: rows LIST-FILTERS-D4F7a and LIST-FILTERS-D4F7b code done, NOT built, NOT tested. Branch worktree-agent-ac6daa964f7e5e587, commits 5f12cbeab (a, also holds the b code: one file) and 5a954bf81 (b dui case). Report agent-reports/d4f7-list-filters2.md.

## Changes (plugins/ui/desktop/desktop_ui.c)
- a) Playlists: fields pl_q/pl_qlen/pl_find_edit (desk struct, next to pl_name); pl_find_rect (right of Name, 240 wide), pl_row_shown (uses sel_uim_lfilter_match, no new matcher); pl_row_at, draw_playlists and the plrow dump loop count display slots, not row indexes, so hit test = drawn rows; pl_find_key (like col_key) routed in the key dispatcher only while pls_id==0; click sets pl_find_edit; collection open clears it; Escape guards extended; dump line `plfind x y w h edit= text=[] shown=`. Label "Filter this list".
- b) Queue: fields q_q/q_qlen/q_find_edit + qf_slot cache; queue_find_rect (after the 4 buttons); queue_filter_sync (called in draw_queue, queue_pointer, dump) lays kept entries out gap-free and hides album headers/dividers while filtering; queue_slot, queue_row_visible (so queue_row_at and dump), queue_max_q16 follow; q_find_key; dump line `qfind ...`; qf_slot freed on close.
- Tests: tests/dui/playlists.cmake (zzz hides all rows, "new" keeps New Playlist) and tests/dui/queue.cmake (ban keeps one of 4 entries at slot 0, count stays 4). No separate sidebar_radio test exists; cases appended to existing dui-playlists and dui-queue tests (no new ctest name, ratchet unchanged).

## Unverified / risks
- Not built, no tests run. clang -fsyntax-only showed 2 errors (~lines 6279, 13780), in code I did not touch (probably main-checkout headers newer than this branch base); none in new code.
- Goldens playlists-/queue-rgba32-1280x800@1.hash will change (new field drawn): need SELECTA_GOLDEN_UPDATE=1 once after approval.
- Playlists test assumes s2_out is still on the Playlists list page and shows a plfind line.
- Queue keyboard list navigation is off while a filter is active; Playlists arrow nav still indexes unfiltered rows, so selection can sit on a hidden row.
- Playlists filter (240 wide) may clip on very narrow windows; not checked.
