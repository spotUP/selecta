# 8c4f Voice Lanes fix (agent ae113b80) - coded, build pending

Design: thoughts/shared/research/2026-11-09-I1230-viz-app-design.md (viz plugin feed); cause in agent-reports/8c4f-lanes-plugin.md.

Commits on fix/8c4f-lanes-plugin (worktree .claude/worktrees/agent-aa9173fceb13e51f1, KEPT):
- 78ea54c41: RP_VIZ_NOTES (tag 0x1031, no clash; 0x1030 was last) + sel_rp_viz_notes_fn; engine binds it for RENDER slots, viz_close calls it when there is no mixer, voice loop never touches a NULL mixer; openmpt adapter reads the pattern note under the cursor per channel (note 1..120 -> Hz 24.8 from C-0 table, shown while channel VU > 0.0005, note-off/cut clears); selecta-cli render prints viz_voices=N viz_dots=N on stdout; ctest viz-lanes-render (tests/m13/viz_lanes_render.cmake).
- 787b9344e: sid adapter RP_VIZ_NOTES from the register mirror (3 voices/chip, gate rising = note_on). Shortcut: PAL clock for all tunes.

Deviations from the brief:
- voices/dots are a separate stdout line, not in the per-block dump line: the dump is compared byte-exact with tests/m13/viz.expected (viz-taps), so changing it would break that golden.
- Test uses selecta-test-mk.mod (SEL_MKMOD), which already plays via openmpt (render-golden-openmpt asserts replayer=openmpt); --rp-config sets replayer options, it cannot force a replayer.

Test verdicts: NONE yet. Cold build queued via buildq (3397 steps, at ~300 when I returned); a bare ninja syntax check is blocked by hook, so compile errors are unverified.
Not done: build, ctest (viz-lanes-render, viz-taps, dui-tv-layout, viz-krakatoa-tv, dui-tv-keys), fail-before-fix proof, merge, worktree removal, Mac eye check. Resume when /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/8c4f7aaa-9ebb-49c8-8ad3-bee55cce9459/scratchpad/lanes-fix.rc exists (ledger TV-LANES-8C4F).
