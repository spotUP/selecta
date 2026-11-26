# I1521a-MODALBUM: Modland album from path

Design: thoughts/shared/designs/2026-11-25-i1521-source-browse.md section 5 item 1, section 4 (Modland Albums).

- Code commit: 2c7e4334 on branch worktree-agent-a679898f26517402b (not merged, not built).
- Files: src/library/sources/modland.c (parse emits album), src/library/sources/modland_sync.c (tags[5], copies
  SEL_SRC_ALBUM to sel_scan_row.album), include/selecta/tags.def (new SEL_SRC_ALBUM 0x701d STR),
  include/selecta/source.h (parse contract comment: out[0..4]), tests/m3/modland_parse_test.c.
- Searched before building: modland rows are built in modland_sync.c queue_row from the source's own path
  parser `parse` (modland.c), which already splits format/artist/name incl. tool-folder and HVSC rules. Extended
  that parser; no new parser. No album tag existed in the SRC range, so one was added at the end (ABI-safe).
- Layout evidence: tests/net/fixtures PROVENANCE "FM sound driver (FMP)/175/Digital Devil Story/PCM03.PVI",
  fixture "Megadrive CYM/_unknown/- misc/sample.cym", and the I809 comment in modland.c measured on the full
  516226-row listing: deep formats are <format>/<artist>/<game>/<file>. Album = first folder after the artist
  (after the tool folder for Ad Lib / Spectrum / Video Game Music); none when the file is in the artist folder;
  HVSC paths get none (own rule, separate row).
- Test: modland_parse_test (ctest modland-parse), new expect_album cases: with album folder (FMP, Video Game
  Music), without (Protracker, Ad Lib flat, HVSC).
- Syntax check: cc -fsyntax-only with the host flags (-std=c99 -Wall -Wextra -Werror -pedantic -Wshadow ...)
  on modland.c, modland_sync.c, modland_parse_test.c: rc=0.
- Re-sync: fills on next sync, no backfill needed. Every Modland sync re-applies the whole allmods listing
  (sync_listing), and the songs upsert sets album = COALESCE(excluded.album, album) unless the user tagged it.
- Unverified: not built, test not run; any golden that prints Modland song album for a deep path may need updating.
