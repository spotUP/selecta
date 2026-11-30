# 8c4f genres design (I1392)

Design: thoughts/shared/designs/2026-11-30-genres-page.md (extends architecture design 9.2, plan I181/T85).

- Root cause: `sel_library_genre_sync` (src/library/db/genre.c:333) is called only by `selecta-cli library genre` (apps/selecta-cli/library.c:1386) and only for local songs; `SEL_SRC_GENRE` (tags.def:489) unused; no genre item kind, chip or filter; no songs.genre index.
- Design: clone I1394 Formats (item kind 10, PART_GENRE, chip appended last) for the page; clone I1440n2 tag chip (COLLECTION_GENRE, sel_uim_genre_*) for the filter; V33 partial index; job.c background genre slot; SRC_GENRE from hippo/UHC, DLNA upnp:genre, DeepSID genre tags.
- Rows I1392a..n with ctests in section 4.
- Open decisions D1-D5 (chip place, "Amiga" fallback genre, streams, ID3, drill facet).
- Unverified: Johan's "custom genre amiga" not found in src/plugins. Real-db genre coverage needs Johan OK for a db copy; live db not opened.
- Not committed (doc and ledger edit left in the main working tree).
