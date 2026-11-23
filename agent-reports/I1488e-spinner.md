# I1488e spinner over portrait
Invariant: the cover spinner shows only while NO cover is on screen.
Root cause (UI draw level): plugins/ui/desktop/desktop_ui.c cover_draw (Now Playing panel and page both call it): when a big view's full-size decode was pending it set wait=cover_pending(d) and drew cover_spinner over the already blitted tile (the portrait). cover_pending is global (art_busy = any art job/batch/pending, or any library cover fetch), so unrelated background art work spun it over a shown portrait for as long as it ran.
Fix: cover_draw no longer spins once a tile is drawn. The spinner remains in the no-cover fallback (draw_nowplaypage else-branch, and the panel path that falls through cover_draw returning 0), i.e. only when nothing is shown. I1455/I1459 download spinner test covers that path.
Not touched: art.c, art_scrape.c, db.c, cover_photo marker.
