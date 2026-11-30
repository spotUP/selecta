# 8c4f Voice Lanes empty on real songs (TV mode) - root cause, fix not yet built

Design: thoughts/shared/designs/2026-11-25-i1522-tv-ui.md section 5.1. Johan (Mac, build 8): "i see no scrolling dots in the music visualizer only an empty lane".

## Cause (measured)

src/engine/engine.c, viz_close (~line 15135):

    sel_mixer* m = (sl != NULL && sl->rp_render == NULL) ? &sl->mixer : NULL;
    uint32_t count = m ? m->voice_count : 0;

Only VOICE-kind replayers (engine mixer) fill voice_count, pitch_q8[] and note_on[]. RENDER-kind replayers (openmpt for real mods, sid for SIDs) leave voice_count 0. HW kind has its own rp_viz_voices path. plugins/viz/lanes/lanes.c draws n = voice_count lanes, so with 0 it draws only the now line: the empty lane.

Measured with main build/sdl `selecta-cli render --viz-dump --output null`:
- Protracker therapy.mod (modland cache): replayer=openmpt, voice_count 0.
- HVSC Misjudgement_Day.sid: replayer=sid, voice_count 0.
- tests songs/selecta-test.mod: 4 voices, because it plays through the VOICE-kind mod replayer. A regression test must force openmpt (`--rp-config`).

The lanes plugin is correct; the bug is the missing feed from RENDER replayers.

## Fix (designed, not yet edited)

1. include/selecta/tags.def: `SEL_TAG(RP, VIZ_NOTES, 0x1031, PTR)` (0x1030 NEEDS_AHI is last).
2. include/selecta/replayer.h next to sel_rp_viz_voices_fn (154-162):
   `typedef uint32_t (*sel_rp_viz_notes_fn)(void* state, uint32_t* pitch_q8, uint8_t* note_on, uint32_t max_voices);`
   Optional, RENDER kind, audio thread, once per block, returns voices filled.
3. src/engine/engine.c: slot field rp_viz_notes bound with the other hooks (~3586). In viz_close, when m == NULL, no hw voices and playing: call it, count = return. Guard the per-voice loop so m is never dereferenced when NULL (scope/peak stay zero; frame is memset by sel_viz_begin).
4. plugins/replayers/openmpt/adapter.c: rp_viz_notes. State keeps viz_pat, viz_row, viz_note[ch]. On a new row read OPENMPT_MODULE_COMMAND_NOTE per channel: 1..120 sets note + note_on=1, >=253 clears. pitch_q8 = Q8 table C-0..B-0 {4186,4434,4698,4978,5274,5588,5920,6272,6645,7040,7459,7902} << octave while get_current_channel_vu_mono > ~0.0005. g_hooks[22] -> [23].
5. apps/selecta-cli/render.c dump_viz_block (~93): add `voices=%u dots=%u` (dots = voices with pitch != 0).
6. ctest viz-lanes-render: selecta-cli render selecta-test.mod --rp-config forcing openmpt, --output null --viz-dump; expect voices=4 and dots>0. Fails before the fix (voices=0).
7. Follow-up: sid adapter (also RENDER) needs the same hook (Hz from SID freq registers, gate rising edge = note_on); SIDs stay empty until then.

## Status

No source edits, no build, no test. Budget (~40 tool calls) spent on locating and measuring the cause. Worktree kept: /Users/spot/Code/MusicPlayer/.claude/worktrees/agent-aa9173fceb13e51f1, branch fix/8c4f-lanes-plugin.
