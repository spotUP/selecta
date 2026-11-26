# library-scan-small-heap: cut :memory: scan heap (2026-11-26)

Branch worktree-agent-af86917e2610d0575, fix commit 58ff4277. One file: src/library/db/db.c (sel_library_open).

## Cause (measured with build/host selecta-cli on scratch copies)

- Reproduced: `library scan --db :memory: --machine a1200 <songs>` -> `scan_failed`, scanned_files=0,
  heap_bytes=688128, db_heap_peak=400640. Same scan into a file DB passes (13 songs, peak 352768).
- Tier split (db.c heap_configure): slot = 4096 + 272 = 4368 B, slots = 688128/8*3/4368 = 59; memsys5 part =
  430416 B.
- A :memory: DB cannot evict: the scanned DB is 79 pages (`PRAGMA page_count` of the same scan into a file).
  79 - 59 = 20 pages overflow into memsys5, each 4368 B rounded up to an 8 KiB block = ~160 KiB of the 430 KiB part.
- V28 added 4 partial indexes (songs_source_year/publisher/album/chip), V29 stickers_origin, V30 dropped
  songs_source_chip and added stickers_name: net +5 indexes = +5 pages = +40 KiB of 8 KiB blocks, plus schema
  objects and a longer INSERT program on songs. That tipped the peak past what memsys5 can serve (power-of-two
  fragmentation; 400640 of 430416 used when the request failed). Same pattern as I687c/I790/I848a/I1400c, which
  each raised the tier instead.

## Fix

`PRAGMA main.page_size=1024` right after sqlite3_open_v2, before the first table, only when the DB is ":memory:"
and the heap is the small tier (g_heap_bytes <= HEAP_SMALL_BYTES). Overflow pages then take 2 KiB blocks
(1024 + 272 -> 2048) instead of 8 KiB, 4x less per overflow page; the first 59 pages still use the slots.
Expected saving roughly 100-120 KiB on this scan (estimate, not measured). Tier stays 672 KiB, no index or
feature dropped, file DBs and larger tiers unchanged (file cache is capped at the slots, never overflows).

## Proof

- Syntax: buildq light lane, host compile_commands flags (-Wall -Wextra -Werror -pedantic -Wshadow) with
  -fsyntax-only on db.c: rc=0

## Unverified

- Not built, ctest not run: the new peak and pass of library-scan-small-heap (all 4 cases: memory/file x
  short/deep root) are unmeasured.
- Index keys over ~230 B spill to overflow pages at 1 KiB page size (more pages for deep paths); expected to stay
  well under the old 8 KiB-per-page cost, unmeasured on the deep-root case.
- Amiga build not syntax-checked (same code path, plain SQL pragma, no new API).
- Ledger line not written: the worktree-isolated agent may not write the main checkout's thoughts/spot/todos.md
  (untracked there); the main thread adds it.
