# Batch-end rig check 2026-11-22 (rig 2, amiberry, 256 MB, no sound)

Build: build/amiga (Release) rebuilt via buildq from main 946f6ff4, rc 0. Rig 2 was free (no build/rig2; other emulators were rig98 and an unrelated Amiberry).
Deployed to SYS:st/: Selecta, selecta-cli, all build/amiga/Players, plastic_galaxy.bbsong (sha256 906cbd75... ok), 40-byte truncated copy, Beepola data (zx48.rom, p1d-samples.bin, svg-table-tail.bin from host `support get`) in SYS:st/sup, BBMP_BEEPOLA_DATA set. Real mod: ~/Downloads/evoke4ch/virgill-that_meme_again.mod.

## 1. I1223e Beepola: FAIL (plastic_galaxy does not play); refusal UNVERIFIED
- Selecta --ui mui, ARexx `QUEUE_ADD SYS:st/pg.bbsong` + `PLAY`: STATUS `last_play_error=open_failed SYS:st/pg.bbsong`, title/path empty, duration 0. No reset or guru.
- Control in same session: `QUEUE_ADD SYS:st/meme.mod` + PLAY: state=playing, position_ms=4608.
- Cause not isolated (bbmp_ay seg not loaded, data dir not visible, or decode refusal). Truncated file not tested separately (would also be open_failed, indistinguishable).
- Amiga selecta-cli render returns rc 1 for every song incl. the mod (stderr invisible via ami exec); cli lists bbmp_ay origin=static, so the cli route does not test the seg.
- `Selecta --play` is not a flag in this tree (T59 rig step stale).

## 2. I1484 source page switch: UNVERIFIED
No source page in the MUI sidebar (Home, Search, Browse Folders, Playlists, Queue, Now Playing, Song Information); ARexx `VIEW_SOURCE hvsc` returns rc 10. Page not located in budget.

## 3. I1486 Sync Sources: UNVERIFIED
Not run. Seen only the startup prompt "Sync your sources / 13 sources not synced for a while" (Never / Not now / Sync now); dismissed with Not now. Nothing-synced status text not observed.

## 4. I1386m Cover Art: UNVERIFIED
Menu Visualizer > "Cover Art" exists in the live menu list. Not selected; draw/resize not seen (no image judge; mod has no cover).

## 5. I1473g9b: not run; agent-reports/I1473g9b-rig-check.md does not exist.

## Housekeeping
Rig 2 stopped. A stale "Selecta" requester (from a failed Execute launch) was on screen at stop. Scratch fixtures in scratchpad are small (<1 MB), left.
