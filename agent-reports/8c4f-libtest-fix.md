# 8c4f library test fixes (commit 9d68cdbbb on main)

## library-items-small-heap
- Seeding 60 000 long-named songs on the 2 MB heap (16 MB machine) ran the heap dry in the INSERTs themselves. The half-seeded, exhausted
  heap explains the earlier "all n=-1": the All query hit NOMEM on a heap the failed seeding had left full. It was not a separate All bug.
- Fixture now seeds on the 256 MB machine (32 MB tier), closes (the last close runs sqlite3_shutdown, heap_release in db.c), and reopens as
  the 16 MB machine. It asserts lib->heap_bytes == 2 MB.
- Expected totals corrected: two artists per album name gives 2 x ALBUMS albums rows (albums table is per name+artist+source).
- Fail-before proven: with the PRAGMA temp_store=FILE line in sel_library_items_op disabled, Albums and All both return -1 on the 2 MB heap.
  With it, albums=60000 and all=120006. So the items.c fix is enough for both chips at that tier.

## library-album-rows
- The fixture fakes a v9 db by undoing the later migrations that are not idempotent. It never undid v24 (uade_key, channels, publisher) or
  v25 (song_strings), so replaying v24 failed with duplicate column uade_key. The test has been broken since I774m added v24.
- Fixed in the fixture, as tests/library_migrate_big_test.c does, dropping v28's songs_source_publisher index first. The migration is
  left unchanged on purpose: a real db reaches v24 only from v23, which has no uade_key column. Existing real dbs at the current
  version (v31) run no migration and are not affected.

## Results
- library-items-small-heap, library-album-rows, library-source-drill PASS. library-items-budget PASS when run alone. It missed once
  (albums warm 214 ms against a 200 ms budget) while running at -j2 beside source-drill.

## Not checked
- The seeding OOM shows that bulk INSERTs of long rows can exhaust the 2 MB heap. A sync on a 16 MB Amiga could hit the same thing. Not investigated.
- library_migrate_big_test drops publisher without first dropping songs_source_publisher. Not run here.
