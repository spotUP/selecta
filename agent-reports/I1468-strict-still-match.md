# I1468 strict still match

Root cause: for a csdbType "sid" answer, CSDb's `releases` is the "used in" list (crack intros, collections, demos reusing the tune).
`csdb_cover` put the first 3 into the cover rotation with no check against the song. Demozoo was not the cause (the 6 cached SIDs carry dz_miss).

Examples (real-db copy, ds_file/ds_csdb of the 6 cached SIDs; old rule picked the first 3 releases):
- The Great Giana Sisters (1987 Time Warp): Giana Sisters Music (Defiers 1988), Watch Out (Masters' Design Group), My First and Last Demo (Wanderer Group).
- Uridium (1986 Hewson): Cad-Cam Demo (Seven-Up Crew), Amadeus X (collection), Uridium Tune (Flying Crackers).
- The Last Ninja (1987 System 3): Aural Mystery 2, Snurry-Demo, BC-Demo.
- Little Computer People (1985 Activision): Siddriver I (Licence Destroyers' Army 1986).

Fix: already on this branch from I1468a (main 24485c2e): `sel_deepsid_csdb_own` (deepsid_info.c) used by `csdb_cover` (art_scrape.c); year == copyright year AND (group in copyright, or name == title / STIL game name); no file answer = no CSDb still. GB64 path (`gb64_cover`) untouched.
This row added only tests: Giana Sisters and Little Computer People shapes in tests/library_deepsid_csdb_thumb_test.c (both yield 0 own releases).

Tests: library-deepsid-csdb-thumb, library-deepsid-gb64 pass (host Debug). Amiga 68020 Release `selecta_library` builds.
Unverified: no live/UI check; stills already stored are purged by I1465c, not here; "Used in" label not in this row.
Deleted: build/ (host + amiga), db copy (884 MB).
