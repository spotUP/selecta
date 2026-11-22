# I1488c backfill of the cover_photo marker

Provenance: composer_art (art_scrape.c) stores the photo through still_add, so the cover row has a `dz_key` sibling (the song key) and the
song's DeepSID folder has a `ds_composer` row with a real `photo` (not composer.png). Album art and folder/url art have no `dz_key`.

Change:
- art.c `sel_art_photo_backfill(db)`: for each artwork album_id with `dz_key` + `cover` and no `cover_photo`, derive the DeepSID folder key
  (art_ds_key, same as composer_art), read its `ds_composer` JSON, and INSERT OR IGNORE `cover_photo` when it names a real photo. Returns rows added.
- db.c: runs once at library open after migrate, guarded by meta key `cover_photo_backfill` (INSERT-if-absent; changes()==1 means first run). Not a
  schema version: the hashed album_id (sel_art_dz_id) cannot be computed in SQL.
- Test: tests/library/cover_photo_backfill_test.c (ctest library-cover-photo-backfill): old photo cover marked, placeholder-photo cover and album
  cover not, second run adds 0.

Known limit (shortcut in code): a cover whose photo fetch failed back then is a screenshot but still has dz_key + a ds_composer photo, so it gets
marked too. Only a refetch could tell. Not covered: other artist-photo sources (none exist).

Root cause found while testing: dz_key stores a song key, and sel_song_key_of cannot resolve `hvsc:` before the hvsc plugin registers (it would wrap the
key as a local path). The backfill therefore uses `ds_key_of_key` (art_ds_key split in two) on the stored key directly; this also makes the startup run
safe before plugins load. Verified: ctest library-cover-photo-backfill prints cover_photo_backfill_ok. Other art/library ctests not rebuilt (budget).
