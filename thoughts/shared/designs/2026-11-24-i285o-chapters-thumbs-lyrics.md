---
date: 2026-11-24
row: I285o
status: design, decisions open (section 9)
extends: thoughts/shared/plans/2026-10-26-youtube-source.md sections 2.1, 3, 4; thoughts/shared/designs/2026-11-23-i285g-youtube-video.md sections 11, 12
---

# YouTube chapters, thumbnails, lyrics (I285o)

Johan 2026-11-24 chose: chapter marks on the scrub bar, cover art, subtitles as lyrics; Mac, text, MUI in lockstep (RULES 0b).
Design only; nothing here is built or measured. Every yt-dlp behaviour marked "unverified" is checked by the first row (section 8, row o1).

## 1. What exists (search and reuse, file:line)

| Need | Exists | Evidence | Reuse |
|---|---|---|---|
| Chapters | No chapter, cue-point or scrub-mark code anywhere | `grep -rni chapter src include plugins` = 0 hits; `marks[` only in `plugins/ui/text/text_ui.c:78` (browse selection, unrelated) | New: one engine field + one uimodel helper |
| Subsongs | Engine subsongs are replayer subsongs | `include/selecta/engine.h:53` `subsong_plus1`, `:143` `subsong, subsong_count` | Not reused (section 2) |
| Seek on a YouTube stream | `youtube:<id>@<s>` restarts yt-dlp, or `ffmpeg -ss` on the finished spool | `plugins/sources/youtube/youtube.c:605-643` (I285l, I285z3) | Chapter jump = a plain SEEK, no new path |
| Scrub bars | Mac seek bar, MUI `Selecta_AASlider`, text bar row | `plugins/ui/desktop/desktop_ui.c:1522-1540,1663-1681`; `plugins/ui/mui/mui_ui.c:1312,1625`; `plugins/ui/text/text_ui.c:2237-2246` | Each bar draws marks from one shared helper |
| Cover for a song with no album row | Demozoo stills: artwork rows under a hashed negative id `sel_art_dz_id(meta key)` plus a `dz_key` row; `art_find` falls back to them | `src/library/db/art.c:70-118`; writer `dz_put` in `src/library/db/art_scrape.c:459-752` | YouTube thumbnail stored the same way: zero UI change, ART lookup already finds it |
| Song-start fetch hook | `sel_library_demozoo_kick(lib, path)` on every open, runs `dz_step` on the job thread | `src/engine/engine.c:12870`; `src/library/db/art_scrape.c:1056-1064,578` | `dz_step` gets a `youtube:` branch first (thumbnail, then return; no Demozoo query for YouTube) |
| HTTP image fetch | `scrape_get(url, buf, stats)` + `is_image` | `src/library/db/art_scrape.c:67,168` | Thumbnail download |
| Meta key across sources | I1465 one meta key per song | `thoughts/shared/designs/2026-11-20-i1465-i1468-source-independent-metadata.md` section 3 | Cover follows the song when I285n saves it to the library |
| Lyrics | Full synced-lyrics stack: parser `sel_lrc` (68k-safe, fixed buffers), engine precedence `.lrc` > song message > DEViLBOX, state fields `lyric_current/prev/next` | `src/library/lyrics.h:14-38`; `src/engine/engine.c:12757-12815,12936-12942`; enum `include/selecta/engine.h:177` | Captions become one more lyric source; parsed into the same `sel_lrc` |
| Lyrics in all three UIs | Shared Now Playing model emits lyric lines; text UI draws them (RULES 9 exemption names lyrics as drawn) | `src/uimodel/nppanel.c:91-93`; `plugins/ui/mui/map/mui_views.c:211`; RULES.md item 9 | No UI work for lyrics in any of the three UIs |
| yt-dlp JSON reader | Streaming `sel_json_*` over a FILE in the plugin | `plugins/sources/youtube/youtube.c:157-196` (`read_entry`) | Chapter parse in the plugin |
| Hermetic yt-dlp tests | Fake `yt-dlp` shell script, `SELECTA_YTDLP_DIRS` hook | `tests/net/youtube_pipe.cmake`, `youtube_search.cmake`, `youtube_playlist.cmake` | New case in `youtube_pipe.cmake` |
| LRC unit test | `tests/lyrics_unit_test.c` | grep `sel_lrc_parse` in tests | VTT cases added there |

## 2. Chapters: scrub-bar marks plus chapter jump, not subsongs (recommended)

Recommendation: marks only, plus "Next Chapter / Previous Chapter" as seeks. Not subsongs.

Why not subsongs: a subsong in this engine is a replayer subsong (`subsong_plus1` reopens the song through the replayer, `subsong_count` drives the subsong UI and history). A YouTube stream is one `pipe:` song; turning chapters into subsongs would need the engine to fake a replayer subsong over a live pipe, change duration and position per chapter (the bar would show one chapter, not the video), and touch queue/history keys. Johan asked for marks on the scrub bar; subsongs give a different bar.

Model:
- Engine: `sel_song_state` gains `chapter_count` and `const sel_chapter* chapters` (start ms, title pointer), valid until next pump, appended at the end (fields are only appended). Cap 64 chapters, 64 bytes per title (YouTube allows many; the rest are dropped). Filled for any source that provides them (hook below); 0 otherwise.
- Current chapter: `chapter_index` computed in the pump like `lyric_line` (`engine.c:12939`).
- Shared helper `sel_uim_chapter_marks(const sel_song_state*, uint32_t width, uint16_t* out, uint32_t cap)` in `src/uimodel/` returns mark positions for a bar `width` units wide (pixels or cells). One helper, three bars.
- Now Playing panel line `SEL_UIM_NP_CHAPTER` "Chapter 3 of 12: <title>" in `nppanel.c` (all three UIs draw panel lines already).
- Jump: two engine commands `CHAPTER_NEXT`, `CHAPTER_PREV` in `include/selecta/commands.def`, each a SEEK to the chapter start (PREV: to the current chapter start when more than 3 s in, else the previous one, as Previous track does). No new seek code.

Where chapters come from: yt-dlp info JSON field `chapters[]` (`start_time`, `title`), see section 5.

## 3. Thumbnails into the existing cover path

- `dz_step` (`art_scrape.c:578`) gets a first branch: key source is `youtube`: if the meta key already has a `cover` row, return; else fetch the thumbnail, `is_image` check, `dz_put(lib, sel_art_dz_id(mk), "cover", ...)` and `dz_put(..., "dz_key", mk)`, return. No Demozoo query for YouTube keys (also removes a pointless lookup today).
- URL: `https://i.ytimg.com/vi/<id>/maxresdefault.jpg`, on 404 `hqdefault.jpg`. Derived from the id, so it needs no yt-dlp field and works for library rows, queue rows and search hits alike. (The info JSON `thumbnail` field is not needed.)
- Search result rows: the search sink keeps no thumbnail today (`youtube.c` has no `thumb` reference). Out of scope; the cover shows from the moment a song plays or when the row is saved. Decision 4 in section 9.
- UIs: no change. Mac and MUI ask ART by song key; `art_find` already falls back to the dz id (`art.c:115`). Text UI: RULES item 9 exemption already covers covers.
- Shape: YouTube thumbnails are 16:9 (hqdefault 4:3 with black bars). Square crop is decision 3.

## 4. Lyrics from subtitles

- New lyric source `SEL_LYRIC_CAPTIONS = 4` (append to the enum at `engine.h:177`). Precedence after `.lrc` and song message, before DEViLBOX (a YouTube key has no DEViLBOX hash anyway).
- Parser: `uint32_t sel_vtt_parse(sel_lrc* out, const char* src, size_t len)` in `src/library/lyrics.c`, filling the same `sel_lrc`. Pure, fixed buffers, so the Amiga build compiles it. Handles: `HH:MM:SS.mmm --> ...` and `MM:SS.mmm --> ...` cue timing lines, cue settings after the times ignored, `<c>`, `<00:00:01.000>` and other inline tags stripped, `&amp; &lt; &gt; &nbsp;` decoded, multi-line cue text joined with a space, NOTE/STYLE/REGION blocks skipped.
- Auto-caption rolling duplicates: YouTube auto captions repeat the previous line in each cue (rolling two-line display). Rule: drop a cue whose text equals the previous kept line; when a cue's first line equals the previous kept line, keep only its new line. Tested with a captured sample (row o1 saves one into `tests/fixtures/`).
- End times are ignored (sel_lrc keeps starts only); a gap longer than 5 s after a cue end inserts an empty line so the old line does not stay up through an instrumental.
- Real vs auto captions and language: decisions 1 and 2.

## 5. Fetching: the same yt-dlp run that plays the song, no second call

The play run already extracts the full info dict; yt-dlp can write side files from that same run (unverified until row o1):
- `--write-info-json -o "infojson:$S/<id>"` writes `$S/<id>.info.json` (holds `chapters`).
- `--write-subs [--write-auto-subs] --sub-langs <list> --sub-format vtt -o "subtitle:$S/<id>"` writes `$S/<id>.<lang>.vtt`.
- `-o -` stays the media output; side files go to the spool folder `g_spool` (`youtube.c:570`).
- Both are written before the media download starts (unverified; yt-dlp's `process_info` order). Cost to measure in o1: the subtitle fetch is one more HTTP request before the first audio byte. Gate: if it adds more than 0.5 s to first sound, subtitles are fetched by the same run after the media instead (`--print-to-file` / `post_process` order), or decision 5 applies.

Changes in the play pipe (`youtube.c:630-641`):
- The spool clean loop keeps `$S/<id>.*` (today it keeps only `$F`, so it would delete the side files of the song itself).
- Flags added only when `start == 0` (a seek restart reuses the side files already on disk).
- Resolver (design section 11): the server builds the yt-dlp argv itself; it gets the same flags and the same spool path in the request (`"spool"` field, validated: absolute, under `$TMPDIR` or /tmp, no `..`). The fallback one-shot command carries the same flags, so both paths write the same files.

Engine pickup: one new optional source hook, appended to `sel_source` (`include/selecta/source.h:93`):
`int (*extras)(const sel_host* host, const char* path, sel_song_extras* out);`
- The youtube plugin fills `out->chapters` from `<id>.info.json` (its own `sel_json_*` reader, reading only `chapters`) and `out->captions` with the path of the best `<id>.*.vtt`. Returns 0 while the files are not there yet.
- The engine calls it from the pump after an open of a source that has the hook, once per second until it returns 1 or 30 s pass (files appear before audio, so normally the first or second call). It reads the VTT into `lyr_file` and calls `lyrics_take`-style code with `SEL_LYRIC_CAPTIONS`. No new thread: the files are local and small (VTT cap = `SEL_LRC_TEXT_MAX` read, the rest dropped).
- Stats: `STAT_YT_CHAPTERS` (chapters taken), `STAT_YT_CAPTIONS` (caption lines taken) for `--stats`, used by tests.

## 6. The three UIs and the Amiga

| | Mac (`plugins/ui/desktop`) | Text (`plugins/ui/text`) | MUI (`plugins/ui/mui`) |
|---|---|---|---|
| Chapter marks | Ticks on the seek bar (1 px, text colour token at reduced alpha), chapter title in the hover tooltip over the bar | Seek bar cells at mark positions drawn as `0x253C` (box cross) instead of `0x2500` / `0x2588` (`text_ui.c:2242`) | `Selecta_AASlider` draws ticks in its draw method (new attribute carrying the mark list) |
| Chapter line | Now Playing panel line (shared model) | same | same |
| Next / Previous Chapter | Song menu and Now Playing context menu items; keyboard Shift+Right / Shift+Left (unverified free: check the action table) | `]` and `[` keys (unverified free) | Menu items in the Control menu |
| Cover | Existing ART path, no change | Exempt (RULES item 9) | Existing ART path, no change |
| Lyrics | Existing lyrics panel, no change | Existing NP lyric lines, no change | Existing lyric view, no change |

Amiga (RULES 4a): the Amiga plays YouTube only through the I285i host relay (design i285g section 12); it has no spool and no yt-dlp. The relay runs the same play pipe on the host, so the side files exist on the host. Recommended: the relay serves `GET /yt/<id>.json` (chapters) and `GET /yt/<id>.vtt` (captions) and `GET /yt/<id>.jpg` (thumbnail proxied; the Amiga then needs no TLS to i.ytimg.com); the youtube source's `extras` hook on the Amiga fetches these over plain HTTP from `sources.youtube_relay`, and `dz_step`'s YouTube branch fetches the cover from the relay when the pref is set. Then MUI gets all three features through the same engine path. This is decision 6.

## 7. Tests (hermetic, host, no network)

- `tests/lyrics_unit_test.c`: `sel_vtt_parse` cases: plain VTT, hour form, inline tags, entities, rolling auto-caption sample (fixture), gap insert, cap overflow.
- `tests/net/youtube_pipe.cmake` new case 5: the fake `yt-dlp` parses its argv for `infojson:` and `subtitle:` output paths and writes a fixture info JSON (3 chapters) and a VTT there before streaming the song. Checks: argv carries `--write-info-json` and the sub flags on a first play, not on an `@<s>` seek; `--stats` shows `yt_chapters=3` and `yt_captions>0`; `STATE`/now-playing output names chapter 1's title; `CHAPTER_NEXT` sends a seek (helper argv log shows `--download-sections '*<start>-'`, or the spool `-ss` path).
- Uimodel unit test for `sel_uim_chapter_marks` (positions at width 100 and width 7, empty list, chapter at 0 ms not drawn).
- Thumbnail: `SELECTA_ART_YT_BASE` env test knob (same pattern as `base_url(env, fallback)` at `art_scrape.c:90`) pointing at a local file server fixture already used by art scrape tests (check `tests/` for the scrape fixture before adding one); asserts a `cover` row under the dz id of the youtube key.
- Relay endpoints (if decision 6 is yes): case in the relay test of branch `i285i-relay`.
- UI goldens: the Mac and MUI seek-bar goldens move only for songs with chapters; existing goldens have none, so no golden moves (unverified: check `dui-ratchet` fixtures for a YouTube song).

## 8. Rows (one agent each; each names this doc's section)

Order: o1 first (it decides flags and the subtitle gate), then o2-o4 in parallel, then the UI rows in lockstep, then o9.

| Row | What | Section | Model |
|---|---|---|---|
| I285o1 | Measure with real yt-dlp: side files from the play run (infojson:/subtitle: templates with `-o -`), written before first audio byte?, added first-sound delay with and without auto subs; capture one real info JSON with chapters and one real auto-caption VTT as fixtures (trimmed, no full transcript of a copyrighted song; a public-domain or CC video) | 5 | sonnet |
| I285o2 | `sel_vtt_parse` in lyrics.c + unit tests + `SEL_LYRIC_CAPTIONS` | 4, 7 | sonnet |
| I285o3 | Source hook `extras`, youtube plugin fills it (chapters JSON + VTT path), play pipe flags + spool keep rule, resolver argv + spool field, engine pickup + chapter state + stats + `CHAPTER_NEXT/PREV`, pipe test case 5 | 2, 5, 7 | opus (cross-file, engine) |
| I285o4 | Thumbnail branch in `dz_step` + test knob + test | 3, 7 | sonnet |
| I285o5 | `sel_uim_chapter_marks` + NP chapter line + unit test | 2, 7 | sonnet |
| I285o6 | Mac: seek bar ticks, tooltip, menu items, keys (names Text o7 and MUI o8) | 6 | sonnet |
| I285o7 | Text: seek bar marks, keys (names Mac o6 and MUI o8) | 6 | sonnet |
| I285o8 | MUI: AASlider marks attribute, Control menu items, rig check (names Mac o6 and Text o7) | 6 | sonnet (opus if the AASlider draw stalls) |
| I285o9 | Amiga relay endpoints `.json/.vtt/.jpg` + Amiga `extras` over HTTP + rig check with a real chaptered video (only if decision 6 = yes; else write the RULES 4a exemption) | 6 | opus |

Builds go through `~/.claude/bin/buildq --purpose "<session>: <task>" -- <build command>`, and only after Johan's build go.

## 9. Decisions for Johan

1. **Which subtitles count as lyrics.** Recommended: real subtitles first, auto captions as fallback. Trade-off: auto captions exist on nearly every video (so most songs get lyrics) but are often wrong and lowercase, and for music they are often just "[Music]"; real-only is clean but rare on music videos.
2. **Caption language.** Recommended: the video's original language (`--sub-langs "orig,en.*"` style), then English. Trade-off: the system language instead would show translated auto captions, which for songs are poor.
3. **Cover shape.** Recommended: square centre crop of the thumbnail (matches every other cover in the grid and Now Playing). Trade-off: the crop cuts the sides of a 16:9 frame (text on the thumbnail may be cut); the full frame would letterbox in the square slots.
4. **Thumbnails in search results.** Recommended: not in this row (cover from first play on). Trade-off: search rows stay text-only on Mac until a follow-up; adding them now means a fetch per hit (25 images per search).
5. **Subtitle cost on first sound.** Recommended: fetch subtitles in the play run only if o1 measures less than 0.5 s added; otherwise after the media starts. Trade-off: lyrics may appear a second or two after the music on a slow line.
6. **Amiga.** Recommended: relay serves chapters, captions and the thumbnail (row o9), so MUI gets all three. Trade-off: one more relay row and a rig check; the alternative is a written RULES 4a exemption (MUI shows none of the three for YouTube).
7. **Chapter jump keys.** Recommended: Next/Previous Chapter as menu items plus Shift+Right/Left on Mac and `]`/`[` in text. Trade-off: marks-only is less work but you cannot skip to a chapter without dragging.

### Johan's answers (2026-11-24)

- Decision 1: NO caption lyrics (Johan chose against the recommendation). The lyrics part is dropped: no subtitle fetch,
  no lyrics rows. Decisions 2 and 5 are moot. Scope is now chapters and thumbnails only.
- Decision 6: the relay serves chapters and the thumbnail (/yt/<id>.json and /yt/<id>.jpg); /yt/<id>.vtt is dropped with lyrics.
- Decision 3: square centre crop. Decision 4: no thumbnails in search results in this row. Decision 7: Next/Previous Chapter menu items, Shift+Right/Left on Mac, `]`/`[` in text.
