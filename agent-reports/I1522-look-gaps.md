---
id: I1522-LOOK
date: 2026-11-25
design: thoughts/shared/designs/2026-11-25-i1522-tv-ui.md sections 3, 4, 5, 8.1, 10, 12
mockup: tools/tv-mockup/index.html
---

# I1522-LOOK: native TV scenes against the mockup

Method: mockup scenes 1-6 shot in Playwright at 1920x1080 (shots deleted after this report), mockup CSS read, native
draw code read (no build allowed). Line numbers are for plugins/ui/desktop/desktop_ui.c before the fix (main f7e8f5f6).
Ranked by how visible each gap is on a TV.

## Gaps found (before the fix)

| Rank | Scene | Mockup shows | Code drew | Where | Fixed |
|---|---|---|---|---|---|
| 1 | Queue, Browse, Search, Ambient | full scenes (5.3-5.6) | only the scene name at 64 px | draw_tvscene 8502-8520 | yes |
| 2 | All | 104 px title, 64 px headings, 120 px clock | text capped at the 32 px desktop atlas (g_sizes) | draw_text / desk_font 1100 | yes: TV atlases at canvas px |
| 3 | Now Playing | art 600 at 96,156, meta block at 760, 12 px radius | art H*5/12 at H/18 margin, old I1390b layout | draw_tvpage 8411-8430 | yes |
| 4 | Now Playing | title 104/108 two lines in ACCENT_TEXT, by-line 48 TEXT, kicker "Playing from" 30 muted | title 32 TEXT one line, artist 16 muted, no kicker | 8437-8442 | yes |
| 5 | Now Playing | fact grid: 3 columns, label 26 muted, value 34 semibold, 2 px divider above | format line 13 px only | 8442 | yes (Format, Channels, then song tags such as Year) |
| 6 | Now Playing | progress 8 px at 944 across 96..1824, TRACK, ACCENT_TEXT fill, elapsed left, -remaining right at 30 px | bar inside meta column, SURFACE/ACCENT, "m:ss / m:ss" 13 px | 8446-8454 | yes |
| 7 | Now Playing | Up Next card 600x112 on SURFACE, cover 88, label 24, title 32 | none; pattern rows instead | 8455-8484 | yes; pattern rows dropped (not in mockup) |
| 8 | All but Ambient | top bar: icon 30 + scene name 28 muted left, clock 30 right | none | - | yes |
| 9 | Visualizer | lower third: cover 136, title 56, by-line 34, facts 26, effect name 28 right; hairline 4 px at bottom 60 | effect only | 8514 | yes |
| 10 | Browse, Search | mini now-playing in the top bar (cover 56, 620 wide, 2 px divider) | none | - | yes |
| 11 | Now Playing | voice lanes strip 1064x112 at 760,796 | none | - | partly: the selected visualizer fills the strip |
| 12 | G grid | green outlines | ACCENT outlines | 8522 | yes: SUCCESS token |

## Still off after the fix

- Backdrop: the mockup tints every scene with a radial gradient from the cover colour, and Ambient blurs and darkens
  the cover. The renderer has no blur or gradient. Native: flat BACKGROUND; the Visualizer lower third gets a flat
  band of BACKGROUND mixed 25% toward SURFACE in place of the scrim gradient. Shadows under art are not drawn.
- Queue rows: no per-row composer, duration or chip badges (the queue entry carries only path and title); the by-line
  shows the format label. Rows have no remote focus yet, so the first upcoming row always carries the selection look.
- Queue subtitle: "N songs" without the total minutes (no per-entry duration in sel_state).
- Search: only the empty state (hint, "Try", chips). The query, results card, Songs and Composers rows need the
  phone or Mac typing path (later design row). Chips are fixed examples.
- Browse: "Jump Back In" uses the queue, not play history; "Sources" tiles are fixed kinds with no counts and are
  not wired to navigation.
- Voice lanes: no per-voice lanes with voice names; the visualizer stands in.
- Ambient clock: weight 300 in the mockup, Inter Regular here (no light face is bundled).
- Facts: Sound Chip, Platform and Source are not separate values in sel_state; they appear only when the song's tags
  carry them.
- 68k image (SEL_DESKTOP_NO_TTF): no run-time atlases, so TV type falls back to the largest desktop size.

## Check

- tests/dui/tv_layout_unit.c: sel_tv_box maps mockup boxes (Now Playing art at 4K, progress bar at 21:9), boxes tile
  without gaps at a non-integer scale (1366x768), and the Queue fits 7 rows inside the safe area.
- clang -fsyntax-only -Wall -Wextra on desktop_ui.c with the build/sdl flags, with and without SEL_DESKTOP_NO_TTF:
  clean. Not built or run; the look is unverified on screen.
