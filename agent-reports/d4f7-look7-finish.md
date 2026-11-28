# I1522-LOOK7 finish (d4f7 agent, 2026-11-27)

Design: thoughts/shared/designs/2026-11-25-i1522-tv-ui.md sections 5.3-5.5, 6.

## Branch state (proof)

- i1522-look7 d52dbe88: on main (`git branch --contains d52dbe88` lists main; `git log main --grep I1522` shows c7a63, 28b91, 06227, d52db).
- i1522-look8 (ae5144bf, merge 020c012a): on main. Holds clock weight (desktop_ui.c:8730 top bar 30/400; Ambient 120/300 Inter Light), wash 1-step dither, song-change, backdrop, queue and Ambient motion. Design 6 line 216 already allows the dither.
- i1522-shelves 07deb2c2 (Composers shelf) and i1522-party 8e8a3542 (Demo Parties shelf + party data): on main (`git branch --contains 8e8a3542` lists main).
- No i1522-* branch or worktree exists any more (`git branch -a --list "*1522*"` empty; `git worktree list` has none).

## Done here

- Cover swap scale 0.96 to 1 on song change (design 6, mockup .artswap), Now Playing scene, plugins/ui/desktop/desktop_ui.c after the cover draw (~line 9676). The cover is drawn at full size, grabbed, the under-pixels restored and the grab box-shrunk into the inset rect, so no art decode per animation size. Replaces the LOOK8 shortcut.
- Syntax check rc=0 (desktop_ui.c, sdl flags). Not built, no tests run.

## Still open

- Selection move 600 ms ease: needs T20 TV navigation (no moving selection yet).
- Ambient zoom smooth sampling: kept as the LOOK8 shortcut (nearest pixel on a blurred backdrop) until a real TV shows steps.
- hippoplayer.se party/party_year fields (other repo), build + ctest dui-tv-layout, dui-tv-keys, engine-library-browse-reads.

## Goldens

Not expected to move: the TV goldens run with a fixed clock and no song change inside a scene (tv_song_ms 0, fade q = 1). If dui-tv-layout or a TV golden moves, it is the Now Playing cover rect.
