# PSID-PLAY-8C4F: rekey PlaySID entries to HVSC (agent a3016c32, 2026-12-05)

Design section: library db schema/migration (src/library/db/schema.c migration chain, v34). Johan decision: "Rekey to HVSC once".
Status: CODED, NOT COMPILED, NOT RUN. Main thread builds and runs ctest.

## Files
- src/library/db/user.c: `sel_playsid_hvsc_key(db, key, len, out, cap)` plus static helpers `words_in`, `longest_word`, `composer_close`, `psid_title`.
- src/library/db/db_internal.h: declaration.
- src/library/db/schema.c: `SCHEMA_V34 = ""` (data only, SCHEMA_FINAL unchanged); `rekey_playsid` run from `migration_apply` (now takes `host`); one INFO log line "library v34: PlaySID keys rekeyed to HVSC matched=N unmatched=M".
- src/library/db/db.h: SEL_LIB_SCHEMA_VERSION 33 -> 34.
- src/library/db/folders.c: playlist_add and playlist_add_song store the HVSC key when the incoming key is a PlaySID one (import path).
- tests/library/schema_tx_test.c: v34 block (ctest library-schema-tx): 4 rekeyed, 1 unmatched kept, liked row rekeyed.
- tests/library/dup_rebuild_empty_test.c: MAX_STMTS_EMPTY + 4 for v34.

## Match rule
Key `modland:pub/modules/PlaySID/<composer>/.../<title>.<ext>`.
- Candidates: `songs WHERE source='hvsc' AND artist LIKE '%<longest composer word>%'`.
- Composer: sel_composer_canon of both; same words in any order, or the shorter name's words all inside the longer one's (shorter needs a word of 3+ letters).
- Title: sel_title_canon of the file stem and of songs.name; roman ii/iii/iv -> 2/3/4; trailing " i"/" 1" dropped; spaces removed; must be equal.
- Rekey only when exactly one HVSC row matches. Otherwise the key stays (unmatched, counted).
- Tables: playlist_entries, liked, kept, ratings, history, cues, notes, flags, stickers; `UPDATE OR IGNORE` so an existing twin row wins.

## Expected hit rate (unverified: Python prototype of the same rule, read-only on ~/.config/selecta/library.db)
- Playlist 3 ("100 most remembered C64 game tunes"): 86 of 99 matched, 0 ambiguous.
- All distinct PlaySID keys: 100 of 119.
- Misses: composer "- unknown" (formula one, gyruss, star trader), handle vs name (Thor/miranda, Laxity, Balrog), title differs (outrun europa levels, harvey smith showjumping, exploding fist).

## Open
- Not built. Check -Werror on user.c/schema.c/folders.c and ctest library-schema-tx, library-dup-rebuild-empty, library-schema-final.
- The dup_rebuild bound (+4) is a guess from statement count; adjust if the test reports a different number.
- Import-time lookup runs one LIKE query per PlaySID insert; fine for playlist imports, not measured.
