# I1465b fill pass for cached ds_file/ds_csdb songs

Analysis: I1465b5 already fills dz_video from the cached ds_file (test "cached song gets dz_video", no fetch). I1465f GB64 still derives from the cached ds_file in csdb_cover (gb64_cover). Song Information rows are parsed at read time from the cached answer. One gap: the "deepsid.tags" sticker was only written on a fresh fetch, so songs cached earlier never got it.

Change: ds_step cached branch now calls ds_tags (local parse, no fetch) before ds_video. src/library/db/art_scrape.c.
Test: tests/library_folder_art_test.c I1465b5 block extended: fixture has tags, asserts sticker "Arp, Cover" and zero new requests. ctest library-folder-art PASS.
Unverified: live network run; GB64 still on cached songs relies on the existing gb64 test, not re-run. build/host (82 MB) deleted.
