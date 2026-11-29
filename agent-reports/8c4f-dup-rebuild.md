# 8c4f library-dup-rebuild-empty (ctest #671)

## Cause
- Not the stale-fixture class of 9d68cdbbb. The fixture already undoes v24/v25 (uade_key, channels, songs_source_publisher, publisher, song_strings).
- The failing line was the statement bound `g_stmts <= MAX_STMTS_EMPTY`: v30 (DROP COLUMN chip) reloads the schema and song_fts reads its
  config twice on that reload, so the empty-table migrate issues 89 statements against a bound of 87. Without the sentinel the regex missed.
- Already fixed in the test (the layer with the bug: the bound, not the library) by commit 4718e8f11 (2026-11-29 15:33), bound now 89.
  A failing run came from a binary or build dir older than that commit.

## Fix
- None needed on current main. items.c / engine.c commits after it do not touch the migrate path.

## Result
- Rebuilt library_dup_rebuild_empty_test from main bd84375a9 (buildq rc=0), ctest -R library-dup-rebuild-empty PASS, 89 statements.

## Not checked
- The bound sits exactly at the measured count, so any future migration step or SQLite upgrade that adds a statement fails it again.
