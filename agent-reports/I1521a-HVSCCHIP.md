# I1521a-HVSCCHIP

Partial: parser + test done; HVSC row fill NOT wired, blocked.

- Blocker: plugins/sources/hvsc/hvsc_sync.c syncs from text files (listing, Songlengths, STIL, credits) via sel_catalogue; no file bytes and no SID model in any of that metadata. A fill needs a place that holds .sid bytes (fetch or local scan of an HVSC copy).
- Added src/library/sid_chips.{c,h}: sel_sid_chips() reads PSID/RSID v2+ flags (offset 0x76, bits 4-5): 01 "MOS 6581", 10 "MOS 8580", 11 both, 00 none.
- Storage scheme (from VGMCHIP 88bd8464): sticker "chip.<name>" via SEL_LIB_REQ_ANNOTATE, value clock Hz (0 or 1000000 if unknown). No new tag or table.
- Test: library-sid-chips (tests/library_sid_chips_test.c, registered in tests/CMakeLists.txt); standalone compile+run prints library_sid_chips_ok.
- Syntax check: cc -std=c99 -Wall -Wextra -fsyntax-only rc=0.
- src/library/CMakeLists.txt: separate target_sources line (not the long one, avoids conflict with VGMCHIP).
- Next: call sel_sid_chips from the local scan (annotate_chips in local.c after VGMCHIP merges) for .sid files; HVSC rows join by path/twin.
