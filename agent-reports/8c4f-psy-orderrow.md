# 8c4f psy order/row (PSY-AMIGA-ORDERROW), 2026-12-05, code only (not compiled, not run)

## Cause
Not a read bug: the psycle adapter never registered SEL_RP_POSITION (plugins/replayers/bbmp_psycle/adapter.c, hook list in
SEL_PLUGIN_ENTRY, was line ~511), so the engine got "0 = not reported" on both Mac and Amiga. The engine runs out of reach of
the adapter (Mac: child process streaming PCM through a pipe; Amiga: whole song pre-rendered to PCM at start), so there was no
live player to ask. Sibling that reports correctly: plugins/replayers/openmpt/adapter.c rp_position (asks libopenmpt live).

## Fix (branch fix/8c4f-psy-orderrow)
- third_party/bbmp_psycle/bbmp/bbmp-psycle.cpp: before each 1024-frame Work() block, record {song frame, _playPosition,
  _lineCounter, playOrder[_playPosition]}. In-process (Amiga) the records go to g_pos and bbpsy_render returns them (new
  pos/blocks out-params, malloc). Child process: when BBMP_PSYCLE_POSFD is set, one 16-byte write per played block to that fd,
  before the block's PCM (skipped blocks of a seek send none). Without the env var the helper behaves as before.
- plugins/replayers/bbmp_psycle/adapter.c: new rp_position hook (g_hooks 14 -> 15). Amiga: rp_render looks up the block of the
  last rendered frame in the table. Mac: run_helper opens a second pipe as the child's fd 3 (non-blocking read end),
  rp_render applies every record whose block start is before the frames read so far (one record read ahead, never blocks;
  records can run ahead at most the PCM pipe's ~16 blocks). Seek restarts the helper and resets the frame counter.

## Test
tests/m3/psycle_decode.sh (ctest `psycle-decode`, label m3): new step runs `selecta-cli script` OPEN acidate.psy, 3 x
`@render 44100`, `@position`, and fails when the SNAPSHOT says order=0 row=0.

## Peak 32767 in the first second (Amiga)
Judgement, unverified: likely a click, not music. The rest of the song sits at 3549..5086 (about -16 dBFS); one full-scale
second is 6-9x that. clip() (bbmp-psycle.cpp:332) only saturates, so the engine produced a value >= 32767 in the first
second: suspects are an uninitialised or denormal machine buffer on the first Work() blocks on 68k/FPU. Not fixed here.
Check: render acidate.psy on Mac (`selecta-cli render acidate.psy --output a.wav --seconds 2`) and compare the first-second
peak; Mac near 5000 = Amiga-only click (new ledger row), Mac also 32767 = the song's own start.

## Unverified
- Nothing compiled or run: Mac build + `ctest -R psycle-decode`, and the Amiga LoadSeg build (bbpsy_render signature changed
  in both files together).
- Amiga rig check of order/row advancing.
- Row is the row at the start of each 1024-frame block (about 23 ms at 44.1 kHz), not sample-exact.
