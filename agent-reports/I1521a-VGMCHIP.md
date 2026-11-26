# I1521a-VGMCHIP report

Design: thoughts/shared/designs/2026-11-25-i1521-source-browse.md sections 1, 3, 4, 5 (Chip level).

## Finding
No chips table and no stored SID model exist (sid.model is only a pref, src/uimodel/features.c:328). The only per-song side-data
store the scan already writes is `stickers` (key, name, value) via SEL_LIB_REQ_ANNOTATE. Reused it: no new table, no schema migration.
Storage contract: one sticker per chip, name `chip.<Name>`, value = clock in Hz. The Chip level reads
`name >= 'chip.' AND name < 'chip/'` (GROUP BY name). SID model can use the same names (`chip.6581`) later.
No existing VGM header parser existed (plugins/replayers/libvgm/adapter.c only probes magic).

## Changes
- src/library/vgm_chips.h, src/library/vgm_chips.c (new): sel_vgm_chips() reads the 41 clock fields, raw or gzip (miniz), field valid
  only below the data offset (>=1.50) or 0x40; masks bits 30/31. sel_vgm_chip_name().
- src/library/sources/local.c: scan_state.chips per queued row; sel_vgm_chips() at queue_row; annotate_chips() after the SCAN_BATCH
  flush sends one ANNOTATE per VGM row with the stickers.
- src/library/CMakeLists.txt: vgm_chips.c in selecta_library.
- tests/library_vgm_chips_test.c + tests/CMakeLists.txt: ctest `library-vgm-chips` (raw, dual flag, truncated, v1.10, gzip stored block, non-vgm).

## Proof
- -fsyntax-only with the project flags (-std=c99 -Wall -Wextra -Werror -pedantic ...): vgm_chips.c rc=0, local.c rc=0, test rc=0.
- Test compiled by hand with miniz.c and run: prints library_vgm_chips_ok. Not run through ctest.

## Unverified / not covered
- Not built through cmake; ctest registration unproven.
- Catalogue sources (modland, hvsc) do not read file bytes, so online VGM rows get no chips; only local scans do.
- Rescan does not delete stale chip stickers (INSERT OR REPLACE only).
- The CHIPS drill SQL itself is another I1521a row; this row only stores the data.
