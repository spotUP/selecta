-- dui-sidebar-genres (I1392f): run after fixture_library.sql. Two genres plus one song without a genre, so the genre page filter is
-- proven (Chiptune 3, Demoscene 2, the sid song none).
UPDATE songs SET genre='Demoscene' WHERE id IN (3, 4);
UPDATE songs SET genre='' WHERE id = 6;
-- I1392p: one radio station tagged Demoscene (a Radio Browser row: stream format, no duration); the Demoscene page lists it with the songs.
INSERT INTO songs(key, source, path, name, artist, album, format, genre, genre_prov, added) VALUES('radiobrowser:st1', 'radiobrowser', 'st1/Demo Radio', 'Demo Radio', 'Sweden - demoscene,chiptune', '', 'Radio - MP3', 'Demoscene', 3, 1700000100);
