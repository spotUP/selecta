# I1521a-PERF: browse levels over 200 ms

Branch fix/8c4f-i1521a-perf, commit 2d37dde2d (one file: src/library/db/items.c).

## Cause
- Letters level, src/library/db/items.c:572-577 (SEL_DRILL_LETTERS):
  1. The "#" count used `artist<>'' AND (artist<'A' OR (artist>='[' AND artist<'a') OR artist>='{')`; an OR of ranges
     cannot seek, so EQP shows `SEARCH ... songs_source_artist (source=?)`: every index entry of the source read.
  2. CTE `n` was inlined into the outer query; EQP lists every scalar subquery twice (WHERE songs>0 + output column),
     so the whole source slice was read about three times (~64 MB cold on modland).
- Formats / artist count / facets: already SEARCH USING COVERING INDEX (prior fixes 8fc2a550, 91e693b3). Formats reads
  the full source slice of songs_source_format (5388 pages, ~22 MB on modland) because it counts every song; that is
  inherent to the query, not a plan defect. Artists level stops early (77 pages, LIMIT). Cold-time spikes there are
  page-cache I/O plus machine load (row history), no fix in this branch.

## Fix
"#" = three range seeks summed; `n AS MATERIALIZED` so each count runs once. Works unchanged under drill_all_sources
(`source IN (...)`) since it only rewrites `source=?1`. No schema change, no new index.

## Measured (sqlite3 3.43 CLI, copy of ~/.config/selecta/library.db, user_version 33, 790k songs, warm OS cache, fresh process)
| query | pages before | pages after | wall before | wall after |
|---|---|---|---|---|
| letters modland (516k) | 16423 | 5690 | 0.31 s | 0.10 s |
| letters hvsc | 1783 | 581 | 0.09 s | 0.04 s |
| letters catrave | 2480 | 845 | 0.08 s | 0.07 s |
| letters 5 sources (IN) | 24447 | 7811 | 0.64 s | 0.14 s |
Output md5-identical before/after for every case above.

## Tests to run
library-source-drill (letters level + budget), composer_test (mentions letters). Build items.c (bundled sqlite 3.54.1 supports MATERIALIZED).

## Unverified
Not compiled or run in ctest (code-only brief). True cold (purged page cache) not measured: no sudo purge.
Formats/all-sources cold time remains bounded by reading the whole source slice; a further cut needs a precomputed
per-source aggregate table, not done.
