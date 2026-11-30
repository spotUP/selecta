-- dui-sidebar-genres (I1392f): run after fixture_library.sql. Two genres plus one song without a genre, so the genre page filter is
-- proven (Chiptune 3, Demoscene 2, the sid song none).
UPDATE songs SET genre='Demoscene' WHERE id IN (3, 4);
UPDATE songs SET genre='' WHERE id = 6;
