# I1223f(l) Beepola mirror URLs

- src/library/support.c: BEEPOLA_URL now http://hippoplayer.se/support/ (plain http: Amiga build has no TLS; same http/https split as DEVILBOX_* in src/library/net/mirrors.c; sel_http_request follows up to 5 redirects, http.h).
- Mirror serves the already-cut pieces, so the three beepola rows now carry size = piece length (16384 / 1024 / 136), sha256 = old piece_sha256, cut_off 0, cut_len 0. Old whole-image size/sha (p1d.img, svg.img) no longer apply to the mirror files. Checks still enforced (size and sha256 of the downloaded bytes). Piece hashes are unchanged.
- No test asserted the old URL (support-dl uses its own fixture manifest, uim-support a 127.0.0.1 one); support-dl asserts manifest_entries=4, still true.
