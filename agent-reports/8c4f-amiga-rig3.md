# 8c4f Amiga rig 3: SEL_SEG_GUARDED abort guard build (build 5), 2026-11-29 (rig 2, amiberry, ram 256, silent)
Setup: selecta-cli (2772516 B) + psycle + 11 claimer modules (not all 104) in DH1:temp/sel8c/, one fresh `selecta-cli script X.sel` per song.
- Mod PASS: virgill-that_meme_again.mod: SONG_OPENED META_DURATION_MS=193777, STATE playing, position_ms 1003 then 2009 (advancing).
- acidate_cut.psy (3000 B) PASS (clean fail, no reset): "Program aborted", "ERROR start_failed DH1:temp/sel8c/acidate_cut.psy", SNAPSHOT position_ms=0, SCAN module_loads=1 free_ram=240011392. Error is start_failed, not open_failed; abort was caught and reported, wasabid still answered after.
- acidate.psy PASS (clean fail, no reset): "ERROR start_failed DH1:temp/sel8c/acidate.psy", position_ms=0, free_ram=232785296 (no "Program aborted" line this time). Does NOT open/play: the file fails at start, so the psycle loader still rejects the real song; only the crash is cured.
- No "Illegal instruction"/CPU reset in any run; ping ok after each. Rig 2 stopped --force, build/rig2 removed by rig.py (rig-saved/2 snapshot 5 MB remains).
- Open: why acidate.psy fails at start (loader reject, endian/throw path) is a separate question.
