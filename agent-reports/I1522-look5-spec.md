# I1522-LOOK5: TV mockup spec and gap list

Source: `tools/tv-mockup/index.html` (frame 1920x1080). Renderer: `plugins/ui/desktop/desktop_ui.c` (TV block, `draw_tvpage` .. `draw_tvscene`).
Design doc: `thoughts/shared/designs/2026-11-25-i1522-tv-ui.md` sections 3, 4, 5.1-5.7, 6, 8, 12.

## Shared

| Item | Mockup value |
|---|---|
| Tokens | background #121214, frame #09090B, panel #141418, surface #1E1E24, surface-raised #2A2A32, surface-hover #34343E, text #C8C8D0, text-muted #A0A0AC, text-disabled #62626E, accent #3B82F6, accent-text #E4E4EA, divider #2C2C34, focus-ring #93C5FD, track #3A3A44 |
| Safe area | 96 left/right, 60 top/bottom |
| Radius | 12 large, 8 small |
| Type | Inter; weights 400 and 600 (clock 300) |
| Backdrop | two tint radials plus a vertical wash; brightness 0.35 on Visualizer, 0.6 on Queue/Browse/Search, full on Now Playing; Ambient uses the blurred cover at 0.55 |
| Cover | radius 12, shadow 0 24px 64px black 50%; generated art reads extension ("MOD", 44/600) over platform ("Amiga", 22) |
| Badge | height 40, padding 4/12, radius 8, surface-raised, accent-text 24/600 |
| Top bar | left 96, top 60, height 56; icon 30, label 28 muted, bold part in text colour; clock 30 right; hidden on Visualizer and Ambient; mini now-playing on Browse and Search |
| Top bar labels | "Playing from **Source**" (music icon), "Queue", "Library" (folder icon), "Search, typed on your Mac" (keyboard icon) |
| Motion | scene crossfade 1.4 s, scene fade 0.6-0.7 s, lower third fades after 7 s, Ambient drift |

## Scenes

| Scene | Layout |
|---|---|
| 1 Now Playing | art 600 at 96,156. Meta 760,156 w1064 h600: kicker 30 muted; title 104/108 600 accent-text, 2 lines; by-line 48/60 text; facts in a 3-column grid at the bottom with a 2 px top border (accent-text 12%), label 26 muted, value 34/600 accent-text: Format, Sound Chip, Channels, Year, Platform, Source. Up Next card 96,796 600x112 radius 12 surface 72%: cover 88, "Up Next" 24 muted, title 32/600 accent-text, by-line 24 muted. Voice lanes 760,796 1064x112 radius 12 surface 72%. Progress bar y944 h8; times 30 muted; centre "Paused" with pause icon. |
| 2 Visualizer | effect over the whole frame on the dark backdrop, no scrim. Lower third: cover 136 radius 12, title 56/64, by-line 34/44, facts 26/34 muted "format · chip · N channels · year"; effect name right, 28 muted, with icon. Hairline at bottom 60, h4. |
| 3 Queue | side: cover 480, "Now Playing" 26, title 44/52, by-line 30, bar. "Up Next" 64/72 accent-text; sub line "N songs, M minutes". Rows from y276, pitch 100, x636..1844: number, cover 72, title 36/44, by-line 28, badges (extension, chip), duration 30 w96. Playing row shows equalizer bars. Bottom fade. |
| 4 Browse | "Library" 64 at 96,132. Shelves from 260, pitch 532 (tiles at 324, next shelf 792). Tiles 320, gap 32; caption 30/38 600 accent-text plus 26/32 muted. Selected tile: scale 1.045, outline 4 accent-text offset 6, shadow. Kind tiles: two overlay circles (white 10%, black 22%) and a 128 icon. Shelves: Sources, Jump Back In, Composers, Demo Parties. |
| 5 Search | icon 64 muted; text 80/92 600 (hint in text-disabled: "Search songs, composers, groups, chips"); caret 4x76 focus-ring after the text; divider. Body from 296: hint line 32 muted with keyboard icon 40; "Try" 32/40 600 muted; chips 32/40, padding 16/28, radius 12, surface, gap 20: Rob Hubbard, ProTracker, MOS 6581, Future Crew, Assembly 1993, Yamaha, 1991. Results: Selected card 560x400, Songs list left 616, Composers row top 488. |
| 6 Ambient | clock right 96, top 72, 120 px weight 300; date 30 muted. Block left 96, bottom 112: cover 300, label 28 muted ("Now Playing" / "Paused"), title 88/96, by-line 44/56, facts 28 muted "format · chip · platform · year"; hairline; drift. |
| Overlays | toast (top 140) and peek (bottom 132): right 96, w600, radius 12, surface-raised, cover 96, label 24, title 34, by-line 26. Toast 6 s on song change in Queue/Browse/Search; peek in the last 20 s on Visualizer/Ambient. |

## Gap list (LOOK4 build of main 184c426f, seen live once, versus the spec)

Status: FIXED = changed in this branch (syntax checked, not built, not seen live). LEFT = not done.

| # | Scene | Gap | Status |
|---|---|---|---|
| 1 | All | Johan's black background: an old pre-backdrop Selecta was still running. The newest build shows the wash. | Not a code gap; relaunch the newest build |
| 2 | Now Playing | top bar read "Now Playing" in one colour; mockup: "Playing from" muted, source bold in text colour | FIXED |
| 3 | Now Playing | facts were the raw engine set ("Duration ms 168960", Patterns, Samples); Platform and Source missing | FIXED (Platform, Source added before the engine tags; Duration dropped) |
| 4 | Now Playing | voice strip showed the cover thumbnail in a grey box when the selected effect was Cover Art or Video; also drawn with no song | FIXED (always a plugin effect, rounded, only with a song) |
| 5 | Now Playing | generated art read "Amiga / song title"; mockup "Amiga / MOD" | FIXED |
| 6 | Now Playing | Up Next card had no by-line; title in text colour | FIXED |
| 7 | Now Playing | no cover shadow | FIXED |
| 8 | Now Playing | no "Paused" state between the times | FIXED |
| 9 | Visualizer | cover in a centred grey box (host-drawn effect), black bars above and below the 16:9 frame on a 16:10 screen, scrim band | FIXED (plugin effect over the whole canvas on the frame colour, scrim removed) |
| 10 | Visualizer | fact line was the format only; effect name had no icon; cover radius 8 | FIXED |
| 11 | Queue | badge text ellipsized ("Ami...") from a rounding loss | FIXED |
| 12 | Queue | "Up Next" heading in text colour; no cover shadow | FIXED |
| 13 | Queue | sub line lacks total minutes; no duration column | LEFT (queue entries carry no length) |
| 14 | Queue | equalizer bars on the playing row; bottom fade | LEFT |
| 15 | Browse | top bar "Browse" with library icon; mockup "Library" with folder icon | FIXED |
| 16 | Browse | kind tiles flat; headings and captions in text colour | FIXED (two circles, accent-text) |
| 17 | Browse | Composers and Demo Parties shelves; selected tile scale and shadow; drill view | LEFT |
| 18 | Search | caret before the hint; four wrong chips, truncated; gap 16; top bar "Search" | FIXED |
| 19 | Search | keyboard icon on the hint line and top bar | LEFT (no keyboard icon found in the icon set; search icon stands in, marked `shortcut:` in code) |
| 20 | Search | results layout (Selected card, Songs, Composers) | LEFT |
| 21 | Ambient | grey blob backdrop (blur of the generated glyph) | FIXED (blur only for a real cover, else the wash) |
| 22 | Ambient | shadow drawn as an offset slab; gap where the by-line is empty; label never "Paused" | FIXED |
| 23 | Ambient | clock weight 300 | LEFT (no light font in the atlas set) |
| 24 | Overlays | toast and peek | LEFT |
| 25 | Motion | crossfades, lower-third fade | LEFT |
| 26 | Cards | 72% alpha fill on the Up Next card and voice strip | LEFT (opaque surface) |
| 27 | All | by-line missing when the song has no artist data (most mods) | LEFT (data, not layout; layouts now close the gap) |
